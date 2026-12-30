// SDK 6 game companion & screen translation host bridge:
// - Per-game toggle in Game Properties (Właściwości gry → Uruchamianie)
// - Screen capture + Windows WinRT OCR + host DeepL translation proxy (keeps deepl_api_key.txt secret)
// - Click-through Direct2D translation overlay over the running game window (borderless / windowed)
#include "launcher.hpp"
#include "../library/description_translation.hpp"
#include "../platform/screen_capture.hpp"
#include "../platform/screen_ocr.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>

using namespace plugins::wire;

namespace {

translator_overlay::Style parseOverlayStyle(std::string_view s) {
    if (s == "subtitle") return translator_overlay::Style::subtitle;
    if (s == "high_contrast") return translator_overlay::Style::high_contrast;
    return translator_overlay::Style::dark_pill;
}

std::vector<translator_overlay::Box> parseOverlayBoxes(const json::Value& response) {
    std::vector<translator_overlay::Box> out;
    const auto* arr = response.get("overlayBoxes");
    if (!arr || arr->type != json::Value::Type::array) return out;
    const size_t limit = std::min<size_t>(arr->elements.size(), 64);
    for (size_t i = 0; i < limit; ++i) {
        const auto& item = arr->elements[i];
        if (item.type != json::Value::Type::object) continue;
        translator_overlay::Box b;
        b.x = static_cast<float>(std::clamp(field(item, "x").numeric, 0.0, 1.0));
        b.y = static_cast<float>(std::clamp(field(item, "y").numeric, 0.0, 1.0));
        b.w = static_cast<float>(std::clamp(field(item, "w").numeric, 0.0, 1.0));
        b.h = static_cast<float>(std::clamp(field(item, "h").numeric, 0.0, 1.0));
        b.text = text_encoding::wideLenient(text(item, "text"));
        b.original = text_encoding::wideLenient(text(item, "original"));
        b.style = parseOverlayStyle(text(item, "style"));
        if (!b.text.empty()) out.push_back(std::move(b));
    }
    return out;
}

// Fulfills SDK 6 `translateRequests` using Launchme's saved DeepL API key without ever exposing the key to plugins.
json::Value fulfillHostTranslateRequests(
    const json::Value& requests_val,
    const std::wstring& deepl_key,
    const std::function<HttpResponse(const std::wstring&, const std::wstring&, const std::string&)>& transport) {
    auto out = json::array();
    if (requests_val.type != json::Value::Type::array) return out;
    const size_t count = std::min<size_t>(requests_val.elements.size(), 16);
    for (size_t i = 0; i < count; ++i) {
        const auto& req = requests_val.elements[i];
        auto ans = object();
        const std::string id = text(req, "id");
        const std::string src_text = text(req, "text");
        const std::string target_code = text(req, "target");
        ans.properties["id"] = string(id);
        if (deepl_key.empty()) {
            ans.properties["ok"] = json::boolean(false);
            ans.properties["error"] = string("No DeepL API key configured in Launchme");
            out.elements.push_back(std::move(ans));
            continue;
        }
        const auto lang = description_translation::fromCode(target_code).value_or(description_translation::Language::pl);
        const std::wstring wtext = text_encoding::wideLenient(src_text);
        const auto url = description_translation::deeplEndpoint(deepl_key);
        const auto headers = description_translation::deeplHeaders(deepl_key);
        const auto body = description_translation::deeplBody(wtext, lang);
        const HttpResponse resp = transport
            ? transport(url, headers, body)
            : httpApi(url, headers, &body, 256 * 1024, 15000);
        const auto parsed = description_translation::deeplRead(resp, wtext, lang);
        ans.properties["ok"] = json::boolean(parsed.ok);
        if (parsed.ok) ans.properties["text"] = string(text_encoding::utf8Lenient(parsed.text));
        else ans.properties["error"] = string(text_encoding::utf8Lenient(parsed.error));
        out.elements.push_back(std::move(ans));
    }
    return out;
}

} // namespace

// Runs on the plugins worker (plugins.cpp): invokes `translateScreen` and fulfills up to 4 rounds of `translateRequests`.
json::Value pluginTranslateScreenRounds(plugins::Manager& manager, const plugins::Job& job) {
    auto params = job.value;
    for (int round = 0; round < 4; ++round) {
        auto response = manager.invoke(job.plugin, "translateScreen", params, job.locale);
        const auto* treqs = response.get("translateRequests");
        if (!treqs || treqs->type != json::Value::Type::array || treqs->elements.empty()) {
            return response;
        }
        if (!job.host_translate) {
            throw std::runtime_error("Plugin requested hostTranslate without manifest permission");
        }
        auto next_params = object();
        if (const auto* g = job.value.get("game")) next_params.properties["game"] = *g;
        if (const auto* m = job.value.get("mode")) next_params.properties["mode"] = *m;
        if (const auto* st = response.get("state")) next_params.properties["state"] = *st;
        next_params.properties["translateResponses"] = fulfillHostTranslateRequests(*treqs, job.deepl_key, job.deepl_transport);
        params = std::move(next_params);
    }
    return object();
}

bool Launcher::pluginCompanionEnabled(const std::string& game_key, const std::string& plugin_id) const {
    if (game_key.empty() || plugin_id.empty()) return false;
    const auto it = settings_.plugin_companions.find(game_key);
    return it != settings_.plugin_companions.end() && it->second.contains(plugin_id);
}

void Launcher::setPluginCompanionEnabled(const std::string& game_key, const std::string& plugin_id, bool enabled) {
    if (game_key.empty() || plugin_id.empty()) return;
    if (enabled) {
        settings_.plugin_companions[game_key].insert(plugin_id);
    } else if (const auto it = settings_.plugin_companions.find(game_key); it != settings_.plugin_companions.end()) {
        it->second.erase(plugin_id);
        if (it->second.empty()) settings_.plugin_companions.erase(it);
    }
}

void Launcher::clearTranslationOverlay() {
    translator_.boxes.clear();
    translator_.status.clear();
    if (translator_.window) translator_.window->hide();
}

void Launcher::applyTranslationOverlay(const std::vector<translator_overlay::Box>& boxes, const std::wstring& status, const RECT* game_rect) {
    translator_.boxes = boxes;
    translator_.status = status;
    if (boxes.empty() && status.empty()) {
        if (translator_.window) translator_.window->hide();
        return;
    }
#ifdef LAUNCHME_UI_TEST
    (void)game_rect;
    return;
#else
    if (!translator_.window) translator_.window = std::make_unique<translator_overlay::Window>();
    RECT target{};
    if (game_rect && game_rect->right > game_rect->left && game_rect->bottom > game_rect->top) {
        target = *game_rect;
    } else if (overlay_target_ && overlay_target_->window && GetWindowRect(overlay_target_->window, &target)) {
        // Aligned to active game window.
    } else {
        target = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    translator_.window->show(target, boxes, status);
#endif
}

void Launcher::handlePluginTranslateResult(const plugins::Result& message) {
    translator_.busy = false;
    if (message.job.generation != static_cast<uint32_t>(translator_.generation)) return;
    if (!message.error.empty()) {
        translator_.last_error = text_encoding::wideLenient(message.error);
        showNotification(NotificationKind::error, tr(L"Tłumacz ekranu"), translator_.last_error);
        if (friends_open_ && panelSection() == side_panel::Section::game) drawerPageRepaint();
        return;
    }
    translator_.last_error.clear();
    if (field(message.response, "clearOverlay").flag) {
        clearTranslationOverlay();
        if (friends_open_ && panelSection() == side_panel::Section::game) drawerPageRepaint();
        return;
    }
    const auto boxes = parseOverlayBoxes(message.response);
    const auto status = text_encoding::wideLenient(text(message.response, "status"));
    const auto note = text_encoding::wideLenient(text(message.response, "message"));
    if (!boxes.empty() || !status.empty()) {
        const RECT bounds{message.job.overlay_rect.left, message.job.overlay_rect.top,
                          message.job.overlay_rect.right, message.job.overlay_rect.bottom};
        applyTranslationOverlay(boxes, status, &bounds);
    }
    if (!note.empty()) {
        showNotification(NotificationKind::download, tr(L"Tłumacz ekranu"), note);
    }
    if (friends_open_ && panelSection() == side_panel::Section::game) drawerPageRepaint();
}

void Launcher::triggerScreenTranslation(const std::string& plugin_id, const Game& game, const std::string& mode) {
    const auto* plugin = plugins_.find(plugin_id);
    if (!plugin || !plugin->enabled || plugin->manifest.sdk < 6) return;
    if (translator_.busy) return;
    translator_.busy = true;
    translator_.active_plugin = plugin_id;
    translator_.active_game_key = gameKey(game);
    const uint64_t gen = ++translator_.generation;

    HWND target_hwnd = nullptr;
    RECT target_rect{};
    if (overlay_target_ && overlay_target_->window) {
        target_hwnd = overlay_target_->window;
        GetWindowRect(target_hwnd, &target_rect);
    }
    const bool allow_host_translate = plugin->manifest.host_translate;
    const std::string source_lang = text(plugin->settings, "source_lang");
    const auto game_json_str = plugins::gameJson(game, plugin->manifest.sdk);
    const auto capture_fn = translator_.capture_override;
    const auto ocr_fn = translator_.ocr_override;
    const auto deepl_fn = translator_.deepl_override;
    const auto key_fn = translator_.deepl_key_override;
    auto post = uiPost();

    work_.start([post, alive = alive_, gen, plugin_id, game, mode, target_hwnd, target_rect,
                 allow_host_translate, source_lang, game_json_str, capture_fn, ocr_fn, deepl_fn, key_fn] {
        if (!alive->load()) return;

        screen_capture::Result cap;
        if (capture_fn) {
            cap = capture_fn();
        } else {
            screen_capture::Request req;
#ifdef _WIN32
            req.target_window = target_hwnd;
#endif
            req.crop_to_window = target_hwnd != nullptr;
            cap = screen_capture::capture(req);
        }

        screen_ocr::Result ocr;
        if (cap.ok) {
            ocr = ocr_fn ? ocr_fn(cap.image, source_lang) : screen_ocr::recognize(cap.image, source_lang);
        } else {
            ocr.error = cap.error.empty() ? L"Screen capture failed" : cap.error;
        }

        const std::wstring deepl_key = allow_host_translate
            ? (key_fn ? key_fn() : userSecret(L"DEEPL_API_KEY", L"deepl_api_key.txt"))
            : std::wstring{};

        auto params = object();
        if (const auto parsed_game = json::parse(game_json_str)) params.properties["game"] = *parsed_game;
        params.properties["mode"] = string(mode);
        params.properties["hostDeeplAvailable"] = json::boolean(!deepl_key.empty());
        params.properties["width"] = json::number(static_cast<double>(cap.image.width));
        params.properties["height"] = json::number(static_cast<double>(cap.image.height));
        auto lines_arr = json::array();
        for (const auto& line : ocr.lines) {
            auto item = object();
            item.properties["text"] = string(line.text);
            item.properties["x"] = json::number(line.x);
            item.properties["y"] = json::number(line.y);
            item.properties["w"] = json::number(line.w);
            item.properties["h"] = json::number(line.h);
            lines_arr.elements.push_back(std::move(item));
        }
        params.properties["ocrLines"] = std::move(lines_arr);
        if (!ocr.ok && !ocr.error.empty()) params.properties["ocrError"] = string(text_encoding::utf8Lenient(ocr.error));

        post([gen, plugin_id, game, params = std::move(params), allow_host_translate, deepl_key, deepl_fn, target_rect](Launcher& self) mutable {
            if (gen != self.translator_.generation) return;
            plugins::Job job;
            job.kind = plugins::Job::Kind::translate_screen;
            job.plugin = plugin_id;
            job.game = game;
            job.generation = static_cast<uint32_t>(gen);
            job.value = std::move(params);
            job.host_translate = allow_host_translate;
            job.deepl_key = deepl_key;
            job.deepl_transport = deepl_fn;
            job.overlay_rect = {target_rect.left, target_rect.top, target_rect.right, target_rect.bottom};
            self.submitPlugin(std::move(job));
        });
    });
}

void Launcher::tickScreenTranslator() {
    const uint64_t now = GetTickCount64();
    if (translator_.pending_translate_at && now >= translator_.pending_translate_at) {
        if (!gameOverlayOpen()) {
            const auto pid = std::exchange(translator_.pending_plugin, {});
            const auto key = std::exchange(translator_.pending_game_key, {});
            translator_.pending_translate_at = 0;
            if (!pid.empty() && !key.empty()) {
                triggerScreenTranslation(pid, trackedGame(key), "screenshot");
            }
            return;
        }
    }
    if (translator_.window && translator_.window->visible()) {
        if (!overlay_target_ || !overlay_target_->window || !IsWindow(overlay_target_->window) ||
            GetForegroundWindow() != overlay_target_->window) {
            clearTranslationOverlay();
        }
        return;
    }
    if (!overlay_target_ || translator_.busy || gameOverlayOpen()) return;
    const auto active_key = overlay_target_->key;
    if (active_key.empty()) return;
    const auto it = settings_.plugin_companions.find(active_key);
    if (it == settings_.plugin_companions.end() || it->second.empty()) return;
    for (const auto& pid : it->second) {
        const auto* plugin = plugins_.find(pid);
        if (!plugin || !plugin->enabled || plugin->manifest.sdk < 6) continue;
        if (text(plugin->settings, "mode") != "live") continue;
        int interval_s = 3;
        const auto iv = text(plugin->settings, "live_interval");
        if (iv == "sec_2" || iv == "2") interval_s = 2;
        else if (iv == "sec_5" || iv == "5") interval_s = 5;
        if (now - translator_.last_live_ms < static_cast<uint64_t>(interval_s) * 1000) continue;
        translator_.last_live_ms = now;
        for (const auto* list : {&public_library_, &private_category_.games}) {
            for (const auto& g : *list) {
                if (gameKey(g) == active_key) {
                    triggerScreenTranslation(pid, g, "live");
                    return;
                }
            }
        }
    }
}

std::string Launcher::translatorCompanionId() const {
    for (const auto& p : plugins_.plugins) {
        if (!p.enabled || !p.error.empty() || p.manifest.sdk < 6) continue;
        for (const auto& c : p.manifest.contributions)
            if (c.kind == "game_companion") return p.manifest.id;
    }
    return {};
}

bool Launcher::translatorConfigured(const plugins::Plugin& plugin) const {
    const std::string provider = text(plugin.settings, "provider");
    if (provider.empty() || provider == "host_deepl") {
        if (translator_.deepl_key_override) return !translator_.deepl_key_override().empty();
        return !userSecret(L"DEEPL_API_KEY", L"deepl_api_key.txt").empty();
    }
    if (provider == "custom_deepl") return !text(plugin.settings, "deepl_key").empty();
    if (provider == "gemini" || provider == "openai") return !text(plugin.settings, "ai_key").empty();
    return false;
}

void Launcher::translatorPanelRows(std::vector<drawer_page::Row>& rows, const std::string& key) {
    using namespace drawer_page;
    const auto pid = translatorCompanionId();
    if (pid.empty()) return;
    const auto* plugin = plugins_.find(pid);
    if (!plugin) return;
    const bool on = pluginCompanionEnabled(key, pid);
    const bool configured = translatorConfigured(*plugin);
    if (!on && !configured) return;

    std::wstring lang = text_encoding::wideLenient(text(plugin->settings, "target_lang"));
    if (lang.empty()) lang = L"PL";
    for (auto& ch : lang) if (ch >= L'a' && ch <= L'z') ch = static_cast<wchar_t>(ch - L'a' + L'A');
    const std::string mode = text(plugin->settings, "mode");
    const bool live = mode == "live";
    const std::string style = text(plugin->settings, "overlay_style");
    int interval_s = 3;
    if (const auto iv = text(plugin->settings, "live_interval"); iv == "sec_2" || iv == "2") interval_s = 2;
    else if (iv == "sec_5" || iv == "5") interval_s = 5;

    std::wstring status;
    if (!on) {
        status = std::wstring(tr(L"Wyłączony")) + L" · " + lang;
    } else if (translator_.busy) {
        status = tr(L"Tłumaczenie ekranu…");
    } else if (!translator_.last_error.empty()) {
        status = translator_.last_error;
    } else if (!translator_.boxes.empty()) {
        status = std::wstring(tr(L"Aktywne napisy")) + L" (" + std::to_wstring(translator_.boxes.size()) + L") · " + lang;
    } else if (live) {
        status = std::wstring(tr(L"Na żywo")) + L" (" + std::to_wstring(interval_s) + L" s) · " + lang;
    } else {
        status = std::wstring(tr(L"Gotowy (na żądanie)")) + L" · " + lang;
    }

    const auto add = [&](Id id, Kind kind, std::wstring title, std::wstring line = {}) -> Row& {
        Row row; row.id = id; row.kind = kind; row.title = std::move(title); row.text = std::move(line);
        rows.push_back(std::move(row));
        return rows.back();
    };
    add(Id::translator_toggle, Kind::toggle, tr(L"Tłumacz ekranu"), std::move(status)).on = on;
    if (!on) return;

    add(Id::translator_now, Kind::action, tr(L"Przetłumacz ekran teraz"),
        tr(L"Ukrywa panel i tłumaczy bieżącą klatkę gry.")).icon = 0xE8C1;
    if (!translator_.boxes.empty()) {
        add(Id::translator_clear, Kind::action, tr(L"Ukryj napisy")).icon = 0xE711;
    }
    auto& mode_row = add(Id::translator_mode, Kind::choice, tr(L"Tryb tłumaczenia"));
    mode_row.options = {tr(L"Na żądanie"), tr(L"Na żywo")};
    mode_row.chosen = live ? 1 : 0;

    auto& style_row = add(Id::translator_style, Kind::choice, tr(L"Styl nakładki"));
    style_row.options = {tr(L"Etykiety"), tr(L"Napisy"), tr(L"Kontrast")};
    style_row.chosen = style == "subtitle" ? 1 : style == "high_contrast" ? 2 : 0;
}

bool Launcher::translatorPanelSet(drawer_page::Id id, int value) {
    using drawer_page::Id;
    if (id != Id::translator_mode && id != Id::translator_style) return false;
    const auto pid = translatorCompanionId();
    if (pid.empty()) return true;
    std::string setting_key, setting_val;
    if (id == Id::translator_mode) {
        setting_key = "mode";
        setting_val = (value % 2 == 1) ? "live" : "screenshot";
    } else {
        setting_key = "overlay_style";
        const int idx = ((value % 3) + 3) % 3;
        setting_val = idx == 1 ? "subtitle" : idx == 2 ? "high_contrast" : "dark_pill";
    }
    for (auto& p : plugins_.plugins) {
        if (p.manifest.id == pid) {
            if (p.settings.type != json::Value::Type::object) p.settings = object();
            p.settings.properties[setting_key] = string(setting_val);
            break;
        }
    }
    plugins::Job job;
    job.kind = plugins::Job::Kind::setting;
    job.plugin = pid;
    job.key = setting_key;
    job.value = string(setting_val);
    submitPlugin(std::move(job));
    drawerPageRepaint();
    return true;
}

bool Launcher::translatorPanelStep(const drawer_page::Row& row, int by) {
    using drawer_page::Id;
    if (row.id != Id::translator_mode && row.id != Id::translator_style) return false;
    const int count = static_cast<int>(row.options.size());
    if (count <= 0) return true;
    const int next = by == 0 ? (row.chosen + 1) % count : std::clamp(row.chosen + by, 0, count - 1);
    if (next == row.chosen) { navigationBoundary(); return true; }
    translatorPanelSet(row.id, next);
    audio_.navigate();
    return true;
}

bool Launcher::translatorPanelActivate(const drawer_page::Row& row, const std::string& key) {
    using drawer_page::Id;
    const auto pid = translatorCompanionId();
    if (pid.empty()) return true;
    switch (row.id) {
    case Id::translator_toggle: {
        const bool next = !pluginCompanionEnabled(key, pid);
        setPluginCompanionEnabled(key, pid, next);
        if (!next) {
            translator_.pending_translate_at = 0;
            translator_.last_error.clear();
            clearTranslationOverlay();
        }
        settingsChanged();
        audio_.context();
        drawerPageRepaint();
        return true;
    }
    case Id::translator_now:
        translator_.last_error.clear();
        if (gameOverlayOpen()) {
            translator_.pending_plugin = pid;
            translator_.pending_game_key = key;
            translator_.pending_translate_at = GetTickCount64() + 140;
            audio_.context();
            dismissGameOverlay();
        } else {
            audio_.context();
            triggerScreenTranslation(pid, trackedGame(key), "screenshot");
        }
        return true;
    case Id::translator_clear:
        clearTranslationOverlay();
        audio_.context();
        drawerPageRepaint();
        return true;
    case Id::translator_mode:
    case Id::translator_style:
        return translatorPanelStep(row, 0);
    default:
        return false;
    }
}
