#include "box_scans.hpp"
#include "artwork_sources.hpp"
#include "image_codec.hpp"
#include "image_compact.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unicode_text.hpp"
#include "../platform/zip_archive.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <mutex>

namespace box_scans {
namespace {
std::mutex list_guard; // The list is replaced only while nobody reads it.
constexpr size_t list_limit = 32 * 1024 * 1024, table_limit = 8 * 1024 * 1024, picture_limit = 24 * 1024 * 1024;
std::filesystem::path folder(const std::filesystem::path& root) { return root / L"artwork" / L"boxes"; }
std::filesystem::path customFolder(const Game& game, const std::filesystem::path& root) {
    const std::string key = gameKey(game);
    const std::wstring platform = hasDisplayPlatform(game) ? game.display_platform.get() :
                                  game.kind == GameKind::nonsteam ? game.platform : std::wstring{};
    const std::string id = key + "|" + text_encoding::utf8(platform);
    uint64_t h = 14695981039346656037ull;
    for (const unsigned char c : id) h = (h ^ c) * 1099511628211ull;
    wchar_t hex[20]{};
    swprintf_s(hex, L"%016llx", static_cast<unsigned long long>(h));
    return folder(root) / L"custom" / hex;
}
Scans readCustom(const Game& game, const std::filesystem::path& root) {
    if (gameKey(game).empty()) return {};
    const auto dir = customFolder(game, root);
    Scans out;
    out.front = file_io::readBytes(dir / L"front.img", picture_limit);
    out.back = file_io::readBytes(dir / L"back.img", picture_limit);
    out.spine = file_io::readBytes(dir / L"spine.img", picture_limit);
    out.medium = file_io::readBytes(dir / L"medium.img", picture_limit);
    return out;
}
// "0a1b2c3d-....-............jpg", as the list's maker writes them: nothing else goes into an address or a path.
bool pictureName(std::string_view name) {
    if (name.size() != 40 || (!name.ends_with(".jpg") && !name.ends_with(".png"))) return false;
    for (size_t i = 0; i < 36; ++i) {
        const char c = name[i];
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}
std::vector<uint8_t> picture(const std::string& name, const std::filesystem::path& root, const Get& get) {
    if (!pictureName(name)) return {};
    const auto copy = folder(root) / L"scans" / (text_encoding::wideLenient(name.substr(0, 36)) + L".img");
    if (auto bytes = file_io::readBytes(copy, picture_limit); !bytes.empty()) return bytes;
    auto response = get(std::wstring(picture_address) + text_encoding::wideLenient(name), L"", picture_limit);
    if (response.status != 200 || response.truncated || !image_codec::probe(response.body)) return {};
    writeCachedImage(copy, response.body);
    return std::move(response.body);
}
// The box's four, side by side: one after another they took about a second the first time.
Scans pictures(const Names& names, const std::filesystem::path& root, const Get& get) {
    const auto ask = [&](const std::string& name) { return std::async(name.empty() ? std::launch::deferred : std::launch::async, [&] { return picture(name, root, get); }); };
    auto back = ask(names.back), spine = ask(names.spine), medium = ask(names.medium);
    Scans out;
    out.front = picture(names.front, root, get);
    out.back = back.get(); out.spine = spine.get(); out.medium = medium.get();
    return out;
}
std::vector<std::string_view> tables(const Game& game) {
    const std::wstring platform = hasDisplayPlatform(game) ? game.display_platform.get() :
                                  game.kind == GameKind::nonsteam ? game.platform : std::wstring{};
    if (platform.empty() || platform == L"PC") return {"PC", "DOS"};
    static constexpr std::string_view known[] = {"DOS", "Amiga", "PS1", "PS2", "PS3", "PS4", "PS5", "PSP", "PS Vita", "Xbox", "Xbox 360", "Xbox One", "Xbox Series",
        "GameCube", "Wii", "Wii U", "Switch", "Switch 2", "DS", "3DS", "N64", "SNES", "NES", "Game Boy", "Game Boy Color", "Game Boy Advance", "Mega Drive",
        "Dreamcast", "Saturn", "Master System"};
    if (platform == L"Retro") return {"Atari 2600", "PC Engine", "Neo Geo", "Famicom Disk System", "Commodore 64", "ZX Spectrum", "Amstrad CPC"};
    if (platform == L"Wii / GameCube") return {"Wii", "GameCube"};
    if (platform == L"Game Boy") return {"Game Boy", "Game Boy Color"};
    for (const auto name : known) if (text_encoding::utf8(platform) == name) return {name};
    return {};
}
}

std::string key(std::wstring_view title) {
    std::wstring plain(title);
    std::erase_if(plain, [](wchar_t c) { return c == L'\u2122' || c == L'\u2120'; }); // Else "tm" and "sm" of the word.
    const auto text = unicode_text::decomposeCompatible(plain);
    std::string out, word;
    const auto close = [&] {
        if (word != "the" && word != "a" && word != "an") out += word;
        word.clear();
    };
    wchar_t inside = 0; // The bracket that ends what is left out.
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (inside) { if (c == inside) inside = 0; continue; }
        if (c == L'(' || c == L'[') {
            const wchar_t end = c == L'(' ? L')' : L']';
            close();
            if (text.find(end, i) != std::wstring::npos) inside = end;
        } else if (c < 128 && ((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z'))) word += static_cast<char>(c);
        else if (c >= L'A' && c <= L'Z') word += static_cast<char>(c - L'A' + 'a');
        else if (c == L'&') { close(); word = "and"; close(); }
        else if (c == L'\'' || c == L'\u2019' || (c >= 0x300 && c <= 0x36f)) continue;
        else close();
    }
    close();
    return out;
}

std::filesystem::path listFile(const std::filesystem::path& config_root) { return folder(config_root) / L"boxes.zip"; }

bool prepare(const std::filesystem::path& config_root, const Get& get) {
    std::lock_guard lock(list_guard);
    const auto file = listFile(config_root);
    std::error_code error;
    const bool here = file_io::isFile(file);
    if (here) {
        const auto written = std::filesystem::last_write_time(file, error);
        // One from before the cartridges' and discs' scans is old at any age.
        zip_archive::Reader reader;
        const bool whole = reader.open(file) && reader.find("Atari 2600.tsv") >= 0;
        if (!error && std::chrono::file_clock::now() - written < (whole ? std::chrono::hours(24 * 30) : std::chrono::hours(1))) return true;
    }
    const auto response = get(std::wstring(list_address), L"", list_limit);
    if (response.status != 200 || response.truncated || response.body.size() < 22) return here;
    std::filesystem::create_directories(file.parent_path(), error);
    auto fresh = file; fresh += L".new";
    if (!atomic_file::write(fresh, std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()))) return here;
    const bool good = [&] { zip_archive::Reader reader; return reader.open(fresh) && reader.find("PC.tsv") >= 0; }(); // Closed again: Windows renames no open file.
    if (good) std::filesystem::rename(fresh, file, error);
    if (!good || error) { std::error_code ignored; std::filesystem::remove(fresh, ignored); return here; }
    return true;
}

// What a title may be called in the list, the likeliest first: itself, its edition spelled out, then the game it is an
// edition or a remaster of ("Rayman Origins Enhanced Edition" and "Diablo II: Resurrected" came in no box of their own).
static std::vector<std::string> spellings(const std::string& wanted) {
    std::vector<std::string> out{wanted};
    const auto add = [&](std::string one) { if (one.size() > 2 && std::find(out.begin(), out.end(), one) == out.end()) out.push_back(std::move(one)); };
    static constexpr std::pair<std::string_view, std::string_view> known[] = { // Sold under the first part's name.
        {"starcraftii", "starcraftiiwingsofliberty"}, {"warcraftiii", "warcraftiiireignofchaos"}, {"warcraftiiireforged", "warcraftiiireignofchaos"}};
    for (const auto& [name, box] : known) if (wanted == name) add(std::string(box));
    std::string_view rest = wanted;
    if (rest.ends_with("gold")) add(wanted + "edition");
    if (rest.ends_with("edition")) {
        rest.remove_suffix(7);
        for (const std::string_view kind : {"gameofyear", "goty", "digitaldeluxe", "deluxe", "gold", "definitive", "special", "complete", "ultimate", "enhanced", "standard", "anniversary", "legendary", "premium", "collectors"})
            if (rest.ends_with(kind)) { rest.remove_suffix(kind.size()); break; }
    } else for (const std::string_view end : {"goty", "gold", "remastered", "remaster", "resurrected", "reforged"})
        if (rest.ends_with(end)) { rest.remove_suffix(end.size()); break; }
    add(std::string(rest));
    return out;
}

std::optional<Names> find(const Game& game, const std::filesystem::path& config_root) {
    const auto wanted = key(game.name);
    if (wanted.empty()) return std::nullopt;
    std::vector<std::string> lists;
    {
        std::lock_guard lock(list_guard);
        zip_archive::Reader reader;
        if (!reader.open(listFile(config_root))) return std::nullopt;
        for (const auto table : tables(game)) if (auto rows = reader.read(std::string(table) + ".tsv", table_limit)) lists.emplace_back(rows->begin(), rows->end());
    }
    for (const auto& title : spellings(wanted)) for (const std::string_view all : lists) {
        const auto start = "\n" + title + "\t";
        size_t at = all.starts_with(std::string_view(start).substr(1)) ? 0 : all.find(start);
        if (at == std::string_view::npos) continue;
        if (all[at] == '\n') ++at;
        auto row = all.substr(at + title.size() + 1);
        row = row.substr(0, row.find('\n'));
        Names names;
        for (auto* one : {&names.front, &names.back, &names.spine, &names.medium}) {
            const auto end = row.find('\t');
            *one = row.substr(0, end);
            row = end == std::string_view::npos ? std::string_view{} : row.substr(end + 1);
            if (!pictureName(*one)) one->clear();
        }
        return names;
    }
    return std::nullopt;
}

Scans cut(const std::vector<uint8_t>& wrap, float spine_share) {
    const auto image = image_codec::decode(wrap);
    if (!image || image->width < 200 || image->height < 100 || image->width < image->height) return {};
    const auto spine = static_cast<uint32_t>(std::lround(static_cast<float>(image->width) * std::clamp(spine_share, 0.01f, 0.2f)));
    const uint32_t side = (image->width - spine) / 2;
    const auto part = [&](uint32_t left, uint32_t width) {
        image_codec::Image one{image_codec::Format::png, width, image->height, std::vector<uint8_t>(static_cast<size_t>(width) * image->height * 4)};
        for (uint32_t y = 0; y < image->height; ++y)
            std::copy_n(image->pixels.data() + (static_cast<size_t>(y) * image->width + left) * 4, static_cast<size_t>(width) * 4, one.pixels.data() + static_cast<size_t>(y) * width * 4);
        return image_codec::encodePng(one);
    };
    return {part(image->width - side, side), part(0, side), part(side, image->width - 2 * side)};
}

bool none(const Game& game, const std::filesystem::path& config_root) {
    return !gameKey(game).empty() && file_io::isFile(customFolder(game, config_root) / L"none");
}

bool saveNone(const Game& game, const std::filesystem::path& config_root) {
    if (gameKey(game).empty()) return false;
    const auto dir = customFolder(game, config_root);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return atomic_file::write(dir / L"none", "1");
}

bool saveCustom(const Game& game, const Scans& box, const std::filesystem::path& config_root, bool whole) {
    if (gameKey(game).empty() || !box.any()) return false;
    const auto dir = customFolder(game, config_root);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (whole || none(game, config_root)) // Another edition's back does not stay behind a new front.
        for (const auto* name : {L"front.img", L"back.img", L"spine.img", L"medium.img"}) std::filesystem::remove(dir / name, ec);
    bool ok = false;
    const auto save = [&](const wchar_t* name, const std::vector<uint8_t>& bytes) {
        if (bytes.empty()) return;
        if (writeCachedImage(dir / name, bytes)) ok = true;
    };
    save(L"front.img", box.front);
    save(L"back.img", box.back);
    save(L"spine.img", box.spine);
    save(L"medium.img", box.medium);
    if (ok) std::filesystem::remove(dir / L"none", ec);
    return ok;
}

// The wrap's three parts, cut once and kept beside it: writing them as PNG takes longer than reading everything else.
static Scans wrapParts(const artwork_sources::Wrap& wrap) {
    const auto part = [&](const wchar_t* name) { auto file = wrap.file; file.replace_extension(name); return file; };
    const auto front = part(L".front.img"), back = part(L".back.img"), spine = part(L".spine.img");
    if (!wrap.file.empty()) {
        Scans kept{file_io::readBytes(front, picture_limit), file_io::readBytes(back, picture_limit), file_io::readBytes(spine, picture_limit), {}};
        if (!kept.front.empty() && !kept.back.empty() && !kept.spine.empty()) return kept;
    }
    auto whole = cut(wrap.bytes, wrap.spine_share);
    if (whole.any() && !wrap.file.empty()) { writeCachedImage(front, whole.front); writeCachedImage(back, whole.back); writeCachedImage(spine, whole.spine); }
    return whole;
}

Scans cached(const Game& game, const std::filesystem::path& config_root) {
    if (none(game, config_root)) return {};
    if (auto custom = readCustom(game, config_root); custom.any()) return custom;
    Scans out;
    if (const auto names = find(game, config_root)) {
        const auto local = [&](const std::string& name) -> std::vector<uint8_t> {
            if (!pictureName(name)) return {};
            return file_io::readBytes(folder(config_root) / L"scans" / (text_encoding::wideLenient(name.substr(0, 36)) + L".img"), picture_limit);
        };
        out.front = local(names->front);
        out.back = local(names->back);
        out.spine = local(names->spine);
        out.medium = local(names->medium);
    }
    if (!out.back.empty()) return out;
    artwork_sources::Context context;
    context.config = config_root;
    context.title = game.name;
    const auto no_net = [](const std::wstring&, const std::wstring&, size_t) -> HttpResponse { return {}; };
    const auto wrap = artwork_sources::gametdbWrap(game, context, no_net);
    if (wrap.bytes.empty()) return out;
    auto whole = wrapParts(wrap);
    if (!whole.any()) return out;
    whole.medium = std::move(out.medium);
    return whole;
}

Scans lookup(const Game& game, const std::filesystem::path& config_root, const Get& get) {
    Scans out;
    if (prepare(config_root, get))
        if (const auto names = find(game, config_root)) {
            out = pictures(*names, config_root, get);
        }
    if (!out.back.empty()) return out;
    // Nobody's back there: the whole wrap from GameTDB (Nintendo's consoles).
    artwork_sources::Context context;
    context.config = config_root;
    context.title = game.name;
    const auto wrap = artwork_sources::gametdbWrap(game, context, get);
    if (wrap.bytes.empty()) return out;
    auto whole = wrapParts(wrap);
    if (!whole.any()) return out;
    whole.medium = std::move(out.medium);
    return whole;
}

Scans scans(const Game& game, const std::filesystem::path& config_root, const Get& get) {
    if (none(game, config_root)) return {};
    if (auto custom = readCustom(game, config_root); custom.any()) return custom;
    return lookup(game, config_root, get);
}
}
