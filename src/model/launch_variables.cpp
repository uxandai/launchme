#include "launch_variables.hpp"
#include "launch_options_catalog.hpp"

#include "../i18n/i18n.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace launch_variables {
namespace {
constexpr Pick hdr_picks[] = {{trKey(L"Automatycznie")}, {trKey(L"Włączone"), "DXVK_HDR", "1"}, {trKey(L"Wyłączone"), "DXVK_NO_HDR", "1"}};
constexpr Pick engine_picks[] = {{trKey(L"Automatycznie")}, {L"D3DMetal", "CX_GRAPHICS_BACKEND", "d3dmetal"}, {L"DXMT", "CX_GRAPHICS_BACKEND", "dxmt"}};
constexpr Pick upscale_picks[] = {{trKey(L"Wyłączone")}, {L"1,5×", "DXMT_CONFIG", "d3d11.metalSpatialUpscaleFactor=1.5"},
                                  {L"2×", "DXMT_CONFIG", "d3d11.metalSpatialUpscaleFactor=2.0"}, {L"3×", "DXMT_CONFIG", "d3d11.metalSpatialUpscaleFactor=3.0"}};

constexpr Card proton_table[] = {
    {"wayland", Section::picture, 0xE770, trKey(L"Natywny Wayland"), trKey(L"Okno gry bez XWaylanda."), "PROTON_ENABLE_WAYLAND", "1", ge | cachy},
    {"hdr", Section::picture, 0xE8B9, L"HDR", trKey(L"Nowe Protony wykrywają go same."), "DXVK_HDR", "1", every, hdr_picks},
    {"fsr4", Section::picture, 0xE945, trKey(L"Ulepsz do FSR 4"), trKey(L"Gry z FSR 3.1, karty AMD."), "PROTON_FSR4_UPGRADE", "1", ge | cachy},
    {"dlss", Section::picture, 0xE896, trKey(L"Nowsze DLSS"), trKey(L"Proton pobiera je sam. Karty NVIDIA."), "PROTON_DLSS_UPGRADE", "1", ge | cachy},
    {"fsr", Section::picture, 0xE740, trKey(L"FSR na pełnym ekranie"), trKey(L"Powiększa niższą rozdzielczość ustawioną w grze."), "WINE_FULLSCREEN_FSR", "1", ge},
    {"gamemode", Section::speed, 0xE945, L"GameMode", trKey(L"Pełna moc procesora na czas gry."), "gamemoderun", nullptr},
    {"performance", Section::speed, 0xEC4A, L"game-performance", trKey(L"CachyOS: tryb wydajności na czas gry. Zamiast GameMode."), "game-performance", nullptr},
    {"mangohud", Section::speed, 0xE9D9, L"MangoHud", trKey(L"Klatki, temperatury i obciążenie w rogu ekranu."), "mangohud", nullptr},
    {"low_latency", Section::speed, 0xE916, trKey(L"DXVK z małym opóźnieniem"), trKey(L"Równiejsze klatki, szybsza reakcja na pada."), "PROTON_DXVK_LOWLATENCY", "1", cachy},
    {"wined3d", Section::trouble, 0xE81E, trKey(L"WineD3D zamiast DXVK"), trKey(L"Dla starych kart i starych gier."), "PROTON_USE_WINED3D", "1"},
    {"no_ntsync", Section::trouble, 0xE895, trKey(L"Bez NTSync"), trKey(L"Gdy gra się zawiesza."), "PROTON_NO_NTSYNC", "1"},
    {"no_esync", Section::trouble, 0xE895, trKey(L"Bez esync"), trKey(L"Gdy gra nie startuje na starszym Protonie."), "PROTON_NO_ESYNC", "1", valve | ge},
    {"no_fsync", Section::trouble, 0xE895, trKey(L"Bez fsync"), trKey(L"Gdy gra przycina na starszym Protonie."), "PROTON_NO_FSYNC", "1"},
    {"steam_deck", Section::trouble, 0xE7FC, trKey(L"Udawaj Steam Decka"), trKey(L"Niektóre gry pomijają wtedy swój launcher."), "SteamDeck", "1"},
    {"sdl", Section::trouble, 0xE7FC, trKey(L"Pad przez SDL"), trKey(L"Gdy gra nie widzi pada."), "PROTON_PREFER_SDL", "1", ge | cachy},
    {"media", Section::trouble, 0xE8B2, trKey(L"Napraw filmiki"), trKey(L"Czarne przerywniki albo bez dźwięku."), "PROTON_MEDIA_FORCE_GST", "1", cachy},
    {"pulse", Section::trouble, 0xE767, trKey(L"Trzeszczący dźwięk"), trKey(L"Większy bufor dźwięku, 60 ms."), "PULSE_LATENCY_MSEC", "60"},
    {"preload", Section::trouble, 0xE711, trKey(L"Bez nakładki Steama"), trKey(L"Gdy gra przycina po dłuższym graniu."), "LD_PRELOAD", "", every, {}, true},
    {"log", Section::diagnostics, 0xE8FD, trKey(L"Log Protona"), trKey(L"Zapis do szukania błędów."), "PROTON_LOG", "1"},
    {"hud", Section::diagnostics, 0xE9D9, trKey(L"Nakładka DXVK"), trKey(L"Klatki, wersja i nazwa karty."), "DXVK_HUD", "fps,version,devinfo"},
};
constexpr Card mac_table[] = {
    {"engine", Section::picture, 0xE81E, trKey(L"Silnik grafiki"), trKey(L"D3DMetal do DirectX 11 i 12, DXMT do starszych gier."), "CX_GRAPHICS_BACKEND", "", every, engine_picks},
    {"dlss", Section::picture, 0xE896, trKey(L"DLSS przez MetalFX"), trKey(L"D3DMetal. Potem włącz DLSS w grze."), "D3DM_ENABLE_METALFX"},
    {"upscale", Section::picture, 0xE740, trKey(L"Skalowanie MetalFX"), trKey(L"DXMT. Zmniejsz rozdzielczość w grze."), "DXMT_CONFIG", "", every, upscale_picks},
    {"ray_tracing", Section::picture, 0xE734, L"Ray tracing", trKey(L"D3DMetal i DirectX 12, najlepiej od M3."), "D3DM_SUPPORT_DXR"},
    {"retina", Section::picture, 0xE770, trKey(L"Pełna rozdzielczość Retina"), trKey(L"Ostrzej, ale dużo więcej pracy dla GPU."), "LAUNCHME_RETINA"},
    {"metal4", Section::speed, 0xE945, trKey(L"Renderer Metal 4"), trKey(L"Od macOS 27 i Game Porting Toolkit 4."), "D3DM_MTL4"},
    {"hud", Section::speed, 0xE9D9, trKey(L"Licznik FPS (Metal HUD)"), trKey(L"Nakładka Apple: klatki, czas GPU, pamięć."), "MTL_HUD_ENABLED"},
    {"no_msync", Section::trouble, 0xE895, trKey(L"Bez MSync"), trKey(L"Gdy gra się zawiesza."), "WINEMSYNC", "0"},
    {"no_avx", Section::trouble, 0xE950, trKey(L"Bez AVX"), trKey(L"Gdy gra nie startuje."), "ROSETTA_ADVERTISE_AVX", "0"},
};

constexpr std::string_view command = "%command%";
bool space(char ch) { return ch == ' ' || ch == '\t'; }

// The words before %command% as typed (quotes and all), and everything after it.
struct Parts {
    std::vector<std::string> words;
    std::string after;
};
std::string_view nameOf(std::string_view word) { // "VAR" of VAR=value; empty for a wrapper.
    const auto equals = word.find('=');
    if (equals == std::string_view::npos || equals == 0 || std::isdigit(static_cast<unsigned char>(word.front()))) return {};
    const auto name = word.substr(0, equals);
    return std::all_of(name.begin(), name.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; }) ? name : std::string_view{};
}
std::string trimmed(std::string_view text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return std::string(text);
}
Parts split(std::string_view text) {
    Parts parts;
    std::vector<size_t> ends; // Where each word ends in the text.
    size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && space(text[at])) ++at;
        if (at >= text.size()) break;
        const size_t start = at;
        char quote = 0;
        for (; at < text.size(); ++at) {
            const char ch = text[at];
            if (quote) {
                if (ch == '\\' && quote == '"' && at + 1 < text.size()) ++at;
                else if (ch == quote) quote = 0;
            } else if (ch == '\\' && at + 1 < text.size()) ++at;
            else if (ch == '"' || ch == '\'') quote = ch;
            else if (space(ch)) break;
        }
        const auto word = text.substr(start, at - start);
        if (word == command) { parts.after = trimmed(text.substr(at)); return parts; }
        parts.words.emplace_back(word);
        ends.push_back(at);
    }
    // No %command%: the variables in front, then the game's arguments.
    const auto first = std::find_if(parts.words.begin(), parts.words.end(), [](const std::string& word) { return nameOf(word).empty(); });
    const auto count = static_cast<size_t>(first - parts.words.begin());
    parts.after = trimmed(text.substr(count ? ends[count - 1] : 0));
    parts.words.resize(count);
    return parts;
}
std::string joined(const Parts& parts) {
    if (parts.words.empty()) return parts.after;
    std::string text;
    for (const auto& word : parts.words) text += word + ' ';
    text += command;
    return parts.after.empty() ? text : text + ' ' + parts.after;
}
std::string unquoted(std::string_view text) {
    std::string result;
    char quote = 0;
    for (size_t at = 0; at < text.size(); ++at) {
        const char ch = text[at];
        if (quote) {
            if (ch == quote) quote = 0;
            else if (ch == '\\' && quote == '"' && at + 1 < text.size() && std::string_view("\"\\$`").find(text[at + 1]) != std::string_view::npos) result += text[++at];
            else result += ch;
        } else if (ch == '"' || ch == '\'') quote = ch;
        else if (ch == '\\' && at + 1 < text.size()) result += text[++at];
        else result += ch;
    }
    return result;
}
std::string word(const std::string& value) {
    const bool plain = !value.empty() && std::all_of(value.begin(), value.end(), [](char ch) {
        return std::isalnum(static_cast<unsigned char>(ch)) || std::string_view("_-.,:/@%+=").find(ch) != std::string_view::npos;
    });
    if (plain) return value;
    std::string result = "\"";
    for (const char ch : value) {
        if (std::string_view("\"\\$`").find(ch) != std::string_view::npos) result += '\\';
        result += ch;
    }
    return result + '"';
}
void put(Parts& parts, std::string_view name, const std::optional<std::string>& value) {
    const auto same = [&](const std::string& item) { return nameOf(item) == name; };
    const auto old = std::find_if(parts.words.begin(), parts.words.end(), same);
    auto at = static_cast<size_t>(old - parts.words.begin()); // In its old place, else after the other variables.
    if (old == parts.words.end())
        at = static_cast<size_t>(std::find_if(parts.words.begin(), parts.words.end(), [](const std::string& item) { return nameOf(item).empty(); }) - parts.words.begin());
    std::erase_if(parts.words, same);
    if (value) parts.words.insert(parts.words.begin() + static_cast<std::ptrdiff_t>(std::min(at, parts.words.size())), std::string(name) + '=' + word(*value));
}
} // namespace

const wchar_t* title(Section section) {
    switch (section) {
    case Section::picture: return trKey(L"Obraz i skalowanie");
    case Section::speed: return trKey(L"Wydajność");
    case Section::trouble: return trKey(L"Gdy gra nie działa");
    case Section::dll: return trKey(L"Biblioteki DLL (WINEDLLOVERRIDES)");
    default: return trKey(L"Szukanie błędów");
    }
}

uint8_t runner(std::string_view name) {
    std::string text(name);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (const auto colon = text.rfind(':'); colon != std::string::npos) text.erase(0, colon + 1); // "launchme:GE-Proton11-11".
    if (text.find("cachy") != std::string::npos) return cachy;
    if (text.find("ge-proton") != std::string::npos || text.find("proton-ge") != std::string::npos) return ge;
    // Valve's: "Proton 10.0", "Proton - Experimental", "proton_9", "proton_hotfix".
    if (!text.starts_with("proton")) return every;
    text.erase(0, 6);
    while (!text.empty() && (space(text.front()) || text.front() == '-' || text.front() == '_')) text.erase(0, 1);
    return !text.empty() && (std::isdigit(static_cast<unsigned char>(text.front())) || text.starts_with("experimental") || text.starts_with("hotfix")) ? valve : every;
}

std::span<const Card> protonCards() { return proton_table; }
std::span<const Card> macCards() { return mac_table; }

std::optional<std::string> value(std::string_view text, std::string_view name) {
    std::optional<std::string> result;
    for (const auto& item : split(text).words) if (nameOf(item) == name) result = unquoted(std::string_view(item).substr(name.size() + 1));
    return result;
}
bool wrapped(std::string_view text, std::string_view wrapper) {
    const auto parts = split(text);
    return std::any_of(parts.words.begin(), parts.words.end(), [&](const std::string& item) { return item == wrapper; });
}
std::string with(std::string_view text, std::string_view name, const std::optional<std::string>& value) {
    auto parts = split(text);
    put(parts, name, value);
    return joined(parts);
}
std::string withWrapper(std::string_view text, std::string_view wrapper, bool on) {
    auto parts = split(text);
    std::erase_if(parts.words, [&](const std::string& item) { return item == wrapper; });
    if (on) { // Before the other wrappers, whose own options may follow them.
        const auto first = std::find_if(parts.words.begin(), parts.words.end(), [](const std::string& item) { return nameOf(item).empty(); });
        parts.words.insert(first, std::string(wrapper));
    }
    return joined(parts);
}

Shown shown(const Card& card, std::string_view text) {
    Shown result;
    if (!card.picks.empty()) {
        for (size_t i = 1; i < card.picks.size(); ++i) {
            const auto now = value(text, card.picks[i].variable);
            if (!now) continue;
            result.on = true;
            if (*now == card.picks[i].value) { result.pick = static_cast<int>(i); result.custom.clear(); return result; }
            result.pick = -1;
            result.custom = *now;
        }
        return result;
    }
    if (!card.value) { result.on = wrapped(text, card.name); return result; }
    const auto now = value(text, card.name);
    if (!now) return result;
    const std::string_view own = card.value;
    if (*now == own) result.on = true;
    else if (own != "0" && !own.empty() && !now->empty() && *now != "0") { result.on = true; result.custom = *now; }
    return result;
}
std::string toggled(const Card& card, std::string_view text, bool on, const std::string& custom) {
    if (!card.value) return withWrapper(text, card.name, on);
    return with(text, card.name, on ? std::optional<std::string>(custom.empty() ? std::string(card.value) : custom) : std::nullopt);
}
std::string picked(const Card& card, std::string_view text, int pick) {
    auto parts = split(text);
    for (const auto& item : card.picks) if (item.variable) put(parts, item.variable, std::nullopt);
    if (pick > 0 && pick < static_cast<int>(card.picks.size())) put(parts, card.picks[static_cast<size_t>(pick)].variable, std::string(card.picks[static_cast<size_t>(pick)].value));
    return joined(parts);
}

bool dllOn(std::string_view text, std::string_view dlls, std::string_view mode) {
    const auto current = value(text, "WINEDLLOVERRIDES");
    if (!current) return false;
    const launch_options_catalog::DllPreset probe{dlls.data(), mode.data(), {L"", L""}};
    // Compare each comma-separated DLL name against current WINEDLLOVERRIDES.
    std::string_view rest = dlls;
    bool any = false;
    while (!rest.empty()) {
        const auto comma = std::min(rest.find(','), rest.size());
        const auto part = rest.substr(0, comma);
        rest.remove_prefix(std::min(comma + 1, rest.size()));
        if (part.empty()) continue;
        any = true;
        const auto got = launch_options_catalog::dllOverride(*current, part);
        if (!got || *got != mode) return false;
    }
    (void)probe;
    return any;
}

std::string toggleDll(std::string_view text, std::string_view dlls, std::string_view mode, bool on) {
    const auto current = value(text, "WINEDLLOVERRIDES").value_or(std::string{});
    const auto updated = launch_options_catalog::withDllOverride(current, dlls, on ? std::optional<std::string_view>(mode) : std::nullopt);
    return with(text, "WINEDLLOVERRIDES", updated.empty() ? std::nullopt : std::optional<std::string>(updated));
}

namespace {
struct Flag { const char* name; const char* value; bool LaunchOptions::* field; };
constexpr Flag flags[] = {
    {"PROTON_USE_WINED3D", "1", &LaunchOptions::wined3d}, {"PROTON_ENABLE_WAYLAND", "1", &LaunchOptions::wayland},
    {"WINE_FULLSCREEN_FSR", "1", &LaunchOptions::fsr}, {"PROTON_FSR4_UPGRADE", "1", &LaunchOptions::fsr4_upgrade},
    {"PROTON_XESS_UPGRADE", "1", &LaunchOptions::xess_upgrade}, {"PROTON_DLSS_UPGRADE", "1", &LaunchOptions::dlss_upgrade},
    {"PROTON_DLSS_INDICATOR", "1", &LaunchOptions::dlss_indicator}, {"PROTON_HIDE_NVIDIA_GPU", "1", &LaunchOptions::hide_nvidia_gpu},
    {"PROTON_FORCE_LARGE_ADDRESS_AWARE", "1", &LaunchOptions::large_address_aware}, {"PROTON_OLD_GL_STRING", "1", &LaunchOptions::old_gl_string},
    {"PROTON_DISABLE_HIDRAW", "1", &LaunchOptions::disable_hidraw}, {"PROTON_PREFER_SDL", "1", &LaunchOptions::prefer_sdl},
    {"PULSE_LATENCY_MSEC", "60", &LaunchOptions::pulse_latency}, {"PROTON_LOG", "1", &LaunchOptions::log},
};
} // namespace

std::vector<LaunchOptions::Variable> fieldVariables(const LaunchOptions& options) {
    std::vector<LaunchOptions::Variable> result;
    const auto add = [&](const char* name, std::string value) { // A variable typed by hand wins over its field.
        if (std::none_of(options.environment.begin(), options.environment.end(), [&](const auto& item) { return item.name == name; })) result.push_back({name, std::move(value)});
    };
    for (const auto& flag : flags) if (options.*flag.field) add(flag.name, flag.value);
    switch (options.hdr) {
    case LaunchOptions::Hdr::on: add("DXVK_HDR", "1"); break;
    case LaunchOptions::Hdr::force: add("PROTON_FORCE_HDR", "1"); break;
    case LaunchOptions::Hdr::off: add("DXVK_NO_HDR", "1"); break;
    default: break;
    }
    using Sync = LaunchOptions::Sync;
    if (options.sync == Sync::ntsync) add("PROTON_USE_NTSYNC", "1");
    if (options.sync == Sync::fsync || options.sync == Sync::esync || options.sync == Sync::wineserver) add("PROTON_NO_NTSYNC", "1");
    if (options.sync == Sync::esync || options.sync == Sync::wineserver) add("PROTON_NO_FSYNC", "1");
    if (options.sync == Sync::wineserver) add("PROTON_NO_ESYNC", "1");
    if (!options.dxvk_hud.empty()) add("DXVK_HUD", options.dxvk_hud);
    return result;
}
void clearFields(LaunchOptions& options) {
    for (const auto& flag : flags) options.*flag.field = false;
    options.hdr = LaunchOptions::Hdr::automatic;
    options.sync = LaunchOptions::Sync::automatic;
    options.dxvk_hud.clear();
}
void foldFields(LaunchOptions& options) {
    auto& list = options.environment;
    const auto has = [&](std::string_view name, std::string_view value) {
        return std::any_of(list.begin(), list.end(), [&](const auto& item) { return item.name == name && item.value == value; });
    };
    const auto drop = [&](std::string_view name) { std::erase_if(list, [&](const auto& item) { return item.name == name; }); };
    for (const auto& flag : flags) if (has(flag.name, flag.value)) { options.*flag.field = true; drop(flag.name); }
    if (has("PROTON_FORCE_HDR", "1")) { options.hdr = LaunchOptions::Hdr::force; drop("PROTON_FORCE_HDR"); if (has("DXVK_HDR", "1")) drop("DXVK_HDR"); }
    else if (has("DXVK_HDR", "1")) { options.hdr = LaunchOptions::Hdr::on; drop("DXVK_HDR"); }
    else if (has("DXVK_NO_HDR", "1")) { options.hdr = LaunchOptions::Hdr::off; drop("DXVK_NO_HDR"); }
    // The field's steps each take the one before too; any other mix stays as typed.
    const bool ntsync = has("PROTON_NO_NTSYNC", "1"), fsync = has("PROTON_NO_FSYNC", "1"), esync = has("PROTON_NO_ESYNC", "1");
    if (ntsync && !(esync && !fsync)) {
        options.sync = esync ? LaunchOptions::Sync::wineserver : fsync ? LaunchOptions::Sync::esync : LaunchOptions::Sync::fsync;
        drop("PROTON_NO_NTSYNC"); if (fsync) drop("PROTON_NO_FSYNC"); if (esync) drop("PROTON_NO_ESYNC");
    } else if (!ntsync && has("PROTON_USE_NTSYNC", "1")) { options.sync = LaunchOptions::Sync::ntsync; drop("PROTON_USE_NTSYNC"); }
    const auto hud = std::find_if(list.begin(), list.end(), [](const auto& item) { return item.name == "DXVK_HUD" && !item.value.empty() && item.value != "0"; });
    if (hud != list.end()) { options.dxvk_hud = hud->value; drop("DXVK_HUD"); }
}
} // namespace launch_variables
