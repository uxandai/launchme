// What Big Box shows beyond a box's front (src/artwork/case_extras.hpp): its back and its spine, asked for with the
// game's manual once a game is looked at there or its page opens; and Instrukcja, the manual read like its booklet
// (src/ui/game_manual_view.hpp; a modal layer, Modal::game_manual), its pages drawn by the system's PDF engine on a worker.
// Without one (Linux) Instrukcja opens the PDF in the desktop's viewer.
#include "launcher.hpp"
#include "../artwork/box_scans.hpp"
#include "../artwork/case_extras.hpp"
#include "../artwork/medium_scan.hpp"
#include "../platform/diagnostics.hpp"
#include "../platform/file_io.hpp"
#include "../platform/pdf_pages.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/user_config.hpp"
#include "../ui/ui_motion.hpp"

#include <algorithm>
#include <cmath>

namespace {
bool emulated(const Game& game) { return game.kind == GameKind::nonsteam && game.app_id && !game.platform.empty() && game.platform != L"PC"; }

struct CaseAsk {
    Game game;
    game_case::Kind kind;
    bool real = false, kept = false; // The scans; or only those already on disk.
};
std::optional<media_relief::Tint> readMedium(std::vector<uint8_t>& medium, const game_case::Kind& kind) {
    if (medium.empty()) return {};
    if (game_case::bareDisc(kind)) { medium = medium_scan::disc(medium); return {}; }
    auto label = medium_scan::label(medium, kind.shape);
    medium = std::move(label.picture);
    return label.shell;
}
// One edition's scans before ScreenScraper's two, which may be another's; those only when they are on disk (else `open`).
CaseArt readCase(const CaseAsk& ask, const std::filesystem::path& root) {
    if (box_scans::none(ask.game, root)) return {}; // Nor ScreenScraper's.
    box_scans::Scans box;
    if (ask.real) box = box_scans::scans(ask.game, root);
    else if (ask.kept) box = box_scans::cached(ask.game, root);
    CaseArt art;
    if (box.back.empty() && emulated(ask.game) && !hasDisplayPlatform(ask.game)) {
        if (file_io::isFile(case_extras::backCopy(ask.game, root)) && (!box.spine.empty() || file_io::isFile(case_extras::sideCopy(ask.game, root)))) {
            box.back = case_extras::back(ask.game, root);
            if (box.spine.empty()) box.spine = case_extras::side(ask.game, root);
        } else art.open = true;
    }
    art.shell = readMedium(box.medium, ask.kind);
    art.front = shareImage(std::move(box.front)); art.back = shareImage(std::move(box.back));
    art.spine = shareImage(std::move(box.spine)); art.medium = shareImage(std::move(box.medium));
    return art;
}
}

// The front of its box may be a scan's (requestCaseExtras).
bool Launcher::boxScansWanted(const Game& game) const {
    return runtime_started_ && (settings_.box_scans || hasDisplayPlatform(game) || library_state_.display_platform.contains(gameKey(game)));
}

// The game as its box is asked for: with the platform chosen for it.
Game Launcher::caseGame(const Game& source) const {
    auto game = source;
    if (const auto it = library_state_.display_platform.find(gameKey(game)); it != library_state_.display_platform.end()) game.display_platform = it->second;
    return game;
}

std::string Launcher::caseArtId(const Game& game) const {
    return gameKey(game) + "|" + text_encoding::utf8Lenient(hasDisplayPlatform(game) ? game.display_platform.get() : std::wstring{}) + (settings_.box_scans ? "|1" : "|0");
}

bool Launcher::caseArtReady(const Game& source) const { return case_art_.contains(caseArtId(caseGame(source))); }

void Launcher::requestCaseExtras(const Game& source) {
    const auto game = caseGame(source);
    const auto key = gameKey(game);
    if (case_extras_key_ == key) return; // Asked already (the answers stay with the renderer and case_manuals_).
    case_extras_key_ = key;
    if (emulated(game) && !case_manuals_.contains(key))
        if (auto local = gameManualFile(game); !local.empty()) case_manuals_[key] = std::move(local);
    const uint32_t generation = ++case_extras_generation_;
    const bool overridden = hasDisplayPlatform(game);
    if (!runtime_started_ || (!emulated(game) && !settings_.box_scans && !overridden)) return;
    const auto id = caseArtId(game);
    std::optional<CaseArt> ready;
    if (const auto* art = case_art_.find(id)) {
        ready = *art;
        caseExtrasArrived(generation, key, id, *ready);
        if (!emulated(game)) return;
    }
    work_.start([ask = CaseAsk{game, big_box::kindOf(game_case::platformOf(game), game.rom), settings_.box_scans, !settings_.box_scans && overridden},
                 key, id, generation, ready = std::move(ready), alive = alive_, hwnd = hwnd_]() mutable {
        const auto post = [&](std::function<void(Launcher&)> run) {
            auto message = std::make_unique<RemoteMessage>();
            message->run = std::move(run);
            if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
        };
        const auto root = userConfigDirectory();
        // The box first: it shows while its back from elsewhere and the manual may still be downloading.
        auto art = ready ? std::move(*ready) : readCase(ask, root);
        if (!ready) post([=](Launcher& app) { app.caseExtrasArrived(generation, key, id, art); }); // Also an empty one: nobody has scanned it, the box need not wait.
        if (!alive->load()) return;
        if (art.open) {
            art.back = shareImage(case_extras::back(ask.game, root));
            if (!alive->load()) return;
            if (!art.spine) art.spine = shareImage(case_extras::side(ask.game, root));
            if (!alive->load()) return;
            art.open = false;
            post([=](Launcher& app) { app.caseExtrasArrived(generation, key, id, art); });
        }
        if (!emulated(ask.game)) return;
        if (const auto manual = case_extras::manual(ask.game, root); !manual.empty())
            post([=](Launcher& app) { if (generation == app.case_extras_generation_) { app.case_manuals_[key] = manual; InvalidateRect(app.hwnd_, nullptr, FALSE); } });
    });
}

// The boxes on either side, one after another, while this one is looked at. Going on elsewhere leaves out the rest.
void Launcher::prefetchCases() {
    const uint32_t turn = ++*case_prefetch_turn_;
    if (!boxShown() || selected_ >= cards_.size() || gameKey(cards_[selected_].game) != case_extras_key_) return;
    std::vector<std::pair<std::string, CaseAsk>> asks;
    for (const int step : {1, -1, 2, -2}) {
        const auto index = static_cast<ptrdiff_t>(selected_) + step;
        if (index < 0 || index >= static_cast<ptrdiff_t>(cards_.size()) || !isGame(cards_[static_cast<size_t>(index)].game)) continue;
        const auto game = caseGame(cards_[static_cast<size_t>(index)].game);
        auto id = caseArtId(game);
        if (!boxScansWanted(game) || case_art_.contains(id)) continue;
        asks.emplace_back(std::move(id), CaseAsk{game, big_box::kindOf(game_case::platformOf(game), game.rom), settings_.box_scans, !settings_.box_scans});
    }
    if (asks.empty()) return;
    work_.start([asks = std::move(asks), turn, now = case_prefetch_turn_, epoch = case_art_epoch_, alive = alive_, hwnd = hwnd_] {
        const auto root = userConfigDirectory();
        for (const auto& [id, ask] : asks) {
            if (!alive->load() || now->load() != turn) return;
            auto message = std::make_unique<RemoteMessage>();
            message->run = [id = id, epoch, art = readCase(ask, root)](Launcher& app) { if (epoch == app.case_art_epoch_ && !app.case_art_.contains(id)) app.case_art_.put(id, art); };
            if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
        }
    });
}

// Something about the scans changed: read again when next asked for.
void Launcher::forgetCaseArt() { case_art_.clear(); ++case_art_epoch_; }

void Launcher::fetchGameBoxScan(const Game& game, bool report_note) {
    const auto key = gameKey(game);
    if (!runtime_started_ || key.empty()) return;
    forgetCaseArt();
    case_extras_key_ = key;
    const uint32_t generation = ++case_extras_generation_;
    const uint64_t props_generation = props_art_generation_;
    const std::wstring platform = hasDisplayPlatform(game) ? game.display_platform.get() :
                                  !game.platform.empty() ? game.platform : std::wstring(L"PC");
    work_.start([game, key, platform, generation, props_generation, report_note,
                 kind = big_box::kindOf(game_case::platformOf(game), game.rom), alive = alive_, hwnd = hwnd_] {
        const auto root = userConfigDirectory();
        auto box = box_scans::scans(game, root);
        if (!alive->load()) return;
        if (box.back.empty() && emulated(game) && !hasDisplayPlatform(game) && !box_scans::none(game, root)) {
            box.back = case_extras::back(game, root);
            if (!alive->load()) return;
            if (box.spine.empty()) box.spine = case_extras::side(game, root);
            if (!alive->load()) return;
        }
        const auto shell = readMedium(box.medium, kind);
        auto message = std::make_unique<RemoteMessage>();
        message->run = [generation, props_generation, report_note, key, platform, box = std::move(box), shell](Launcher& app) mutable {
            auto front = box.front.empty() ? ImageBytes{} : shareImage(std::move(box.front));
            auto back = box.back.empty() ? ImageBytes{} : shareImage(std::move(box.back));
            auto spine = box.spine.empty() ? ImageBytes{} : shareImage(std::move(box.spine));
            auto medium = box.medium.empty() ? ImageBytes{} : shareImage(std::move(box.medium));
            if (generation == app.case_extras_generation_) {
                app.renderer_.setCaseFront(key, front);
                app.renderer_.setCaseBack(key, back);
                app.renderer_.setCaseSide(key, spine);
                app.renderer_.setCaseMedium(key, medium, shell);
            }
            if (app.custom_editor_.open && props_generation == app.props_art_generation_ &&
                gameKey(app.launch_choices_.game) == key) {
                auto preview = front ? front : back ? back : spine ? spine : medium;
                app.props_art_[6] = preview;
                if (report_note) {
                    app.custom_editor_.error.clear();
                    if (preview) {
                        app.custom_editor_.note = std::wstring(tr(L"Pobrano skan pudełka")) + L" (" + platform + L")";
                        app.custom_editor_.note_failed = false;
                    } else {
                        app.custom_editor_.note = std::wstring(tr(L"Brak skanu dla platformy")) + L": " + platform;
                        app.custom_editor_.note_failed = true;
                    }
                }
            }
            InvalidateRect(app.hwnd_, nullptr, FALSE);
        };
        if (alive->load() && PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
    });
}

void Launcher::caseExtrasArrived(uint32_t generation, const std::string& key, const std::string& id, const CaseArt& art) {
    if (generation != case_extras_generation_) return;
    case_art_.put(id, art);
    case_scans_done_ = key;
    if (art.front) renderer_.setCaseFront(key, art.front);
    if (art.back) renderer_.setCaseBack(key, art.back);
    if (art.spine) renderer_.setCaseSide(key, art.spine);
    if (art.medium) renderer_.setCaseMedium(key, art.medium, art.shell);
    prefetchCases();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Skany pudełek" was just switched on: the list of scans, so the first box does not wait for it.
void Launcher::fetchBoxList() {
    if (!runtime_started_) return;
    work_.start([alive = alive_] { if (alive->load() && !box_scans::prepare(userConfigDirectory())) diagnostics::log("warning", "box scans: the list could not be downloaded"); });
}

std::filesystem::path Launcher::gameManualFile(const Game& game) const {
    if (const auto found = case_manuals_.find(gameKey(game)); found != case_manuals_.end()) return found->second;
    if (!emulated(game)) return {};
    auto copy = case_extras::manualCopy(game, userConfigDirectory());
    return file_io::isFile(copy) ? copy : std::filesystem::path{};
}

bool Launcher::gameManualAvailable(const Game& game) const { return !gameManualFile(game).empty(); }

void Launcher::openGameManual(const Game& game) {
    const auto file = gameManualFile(game);
    if (file.empty()) { navigationBoundary(); return; }
    if (!pdf_pages::available()) {
        ShellExecuteW(hwnd_, L"open", file.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    auto& state = manual_;
    state.open = true; state.key = gameKey(game); state.title = game.name; state.file = file;
    state.pages = 0; state.spread = 0; state.zoomed = false; state.pan_x = state.pan_y = 0; state.failed = false;
    state.stick_x = state.stick_y = 0;
    state.broken.clear();
    ++state.generation;
    manual_pending_.clear();
    renderer_.clearManualPages();
    if (!settings_.screen_transitions) state.alpha = 1;
    audio_.context();
    requestManualPages();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::closeGameManual() {
    if (!manual_.open) return;
    manual_.open = false;
    if (!settings_.screen_transitions) manual_.alpha = 0;
    audio_.navigate();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// The spread shown, then the next and the one before: drawn on a worker, one page after another.
void Launcher::requestManualPages() {
    auto& state = manual_;
    if (!state.open || state.failed) return;
    std::vector<int> wanted;
    const auto want = [&](int page) {
        if (page < 0 || (state.pages > 0 && page >= state.pages) || manual_pending_.contains(page) || renderer_.hasManualPage(page) ||
            state.isBroken(page)) return;
        if (std::find(wanted.begin(), wanted.end(), page) == wanted.end()) wanted.push_back(page);
    };
    if (state.pages <= 0) want(0); // Its first page tells how many there are.
    else
        for (const int spread : {state.spread, state.spread + 1, state.spread - 1}) {
            if (spread < 0 || spread >= manual_ui::spreadCount(state.pages)) continue;
            const auto [first, second] = manual_ui::pagesOf(spread, state.pages);
            want(first); want(second);
        }
    if (wanted.empty()) return;
    for (const int page : wanted) manual_pending_.insert(page);
    if (manual_render_) {
        // Tests: drawn at once.
        for (const int page : wanted) {
            auto rendered = manual_render_(state.file, page, manual_ui::page_width);
            manualPageArrived(state.generation, page, rendered.count, std::move(rendered.png));
        }
        return;
    }
    // The pages wanted, from one reading of the document; each posted as it is drawn.
    work_.start([file = state.file, wanted, generation = state.generation, alive = alive_, hwnd = hwnd_] {
        pdf_pages::render(file, wanted, manual_ui::page_width, [&](int page, pdf_pages::Page rendered) {
            if (!alive->load()) return false;
            if (rendered.png.empty())
                diagnostics::log("warning", L"Manual page " + std::to_wstring(page + 1) + L" of " + file.filename().wstring() + L" not drawn: " +
                                                (rendered.error.empty() ? std::wstring(L"no picture") : rendered.error));
            auto message = std::make_unique<RemoteMessage>();
            message->run = [generation, page, count = rendered.count, png = std::move(rendered.png)](Launcher& app) mutable {
                app.manualPageArrived(generation, page, count, std::move(png));
            };
            if (PostMessageW(hwnd, remote_message, 0, reinterpret_cast<LPARAM>(message.get()))) message.release();
            return true;
        });
    });
}

void Launcher::manualPageArrived(uint32_t generation, int page, int count, std::vector<uint8_t> png) {
    auto& state = manual_;
    if (generation != state.generation) return;
    manual_pending_.erase(page);
    if (count > 0) state.pages = count;
    else if (page == 0 && state.pages <= 0) state.failed = true;
    if (!png.empty()) renderer_.setManualPage(page, shareImage(std::move(png)));
    else if (!state.isBroken(page)) state.broken.push_back(page); // Shown as such: no waiting on it.
    requestManualPages();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::manualTurn(int spreads) {
    auto& state = manual_;
    const int last = std::max(0, manual_ui::spreadCount(state.pages) - 1);
    const int next = std::clamp(state.spread + spreads, 0, last);
    if (next == state.spread) { navigationBoundary(); return; }
    state.spread = next;
    state.pan_x = state.pan_y = 0;
    audio_.navigate();
    requestManualPages();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::manualKey(WPARAM key, bool repeated) {
    auto& state = manual_;
    switch (key) {
    case VK_LEFT: case VK_PRIOR: manualTurn(-1); break;
    case VK_RIGHT: case VK_NEXT: case VK_TAB: manualTurn(1); break;
    case VK_UP: if (state.zoomed) state.pan_y = std::max(-1.0f, state.pan_y - 0.34f); break;
    case VK_DOWN: if (state.zoomed) state.pan_y = std::min(1.0f, state.pan_y + 0.34f); break;
    case VK_RETURN: case VK_SPACE:
        if (!repeated) { state.zoomed = !state.zoomed; state.pan_x = state.pan_y = 0; audio_.navigate(); }
        break;
    case VK_ESCAPE: case VK_BACK: if (!repeated) closeGameManual(); break;
    default: return;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::manualClick(float x, float) {
    const auto view = dialogViewport();
    manualTurn(x < view.width * 0.5f ? -1 : 1);
}

bool Launcher::tickGameManual(float dt) {
    auto& state = manual_;
    const float alpha = state.alpha, pan_x = state.pan_x, pan_y = state.pan_y;
    state.alpha = state.open ? std::min(1.0f, state.alpha + ui_motion::part(dt, 1.0f / 6)) : std::max(0.0f, state.alpha - ui_motion::part(dt, 1.0f / 6));
    if (state.open && state.zoomed && (state.stick_x != 0 || state.stick_y != 0)) {
        state.pan_x = std::clamp(state.pan_x + state.stick_x * dt * 1.4f, -1.0f, 1.0f);
        state.pan_y = std::clamp(state.pan_y - state.stick_y * dt * 1.4f, -1.0f, 1.0f);
    }
    return state.alpha != alpha || state.pan_x != pan_x || state.pan_y != pan_y;
}

// Reading: the right stick moves round a zoomed spread.
void Launcher::manualStick(int16_t x, int16_t y) {
    const auto axis = [](int16_t raw) {
        constexpr float dead = 8689.0f / 32767.0f;
        const float value = std::clamp(raw / 32767.0f, -1.0f, 1.0f);
        return std::abs(value) < dead ? 0.0f : std::copysign((std::abs(value) - dead) / (1 - dead), value);
    };
    const float sx = axis(x), sy = axis(y);
    if (sx == manual_.stick_x && sy == manual_.stick_y) return;
    manual_.stick_x = sx; manual_.stick_y = sy;
    if (sx != 0 || sy != 0) { noteUserInput(); InvalidateRect(hwnd_, nullptr, FALSE); }
}
