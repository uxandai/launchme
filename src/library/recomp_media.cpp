#include "recomp_media.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"
#include "disc_identity.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <set>

namespace recomp {
namespace fs = std::filesystem;
namespace {
using Bytes = std::vector<uint8_t>;

Bytes readAt(std::ifstream& input, uint64_t offset, size_t size) {
    Bytes bytes(size);
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    bytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, input.gcount())));
    return bytes;
}
uint32_t le32(const Bytes& b, size_t at) { return at + 4 <= b.size() ? b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<uint32_t>(b[at + 3]) << 24 : 0; }
uint32_t be32(const Bytes& b, size_t at) { return at + 4 <= b.size() ? static_cast<uint32_t>(b[at]) << 24 | b[at + 1] << 16 | b[at + 2] << 8 | b[at + 3] : 0; }
std::string hex32(uint32_t value) { char out[9]; snprintf(out, sizeof(out), "%08X", static_cast<unsigned>(value)); return out; }
std::string hex64(uint64_t value) { char out[17]; snprintf(out, sizeof(out), "%016llX", static_cast<unsigned long long>(value)); return out; }
std::string printable(const Bytes& b, size_t at, size_t size) {
    std::string text;
    for (size_t i = at; i < at + size && i < b.size(); ++i) {
        const auto c = static_cast<char>(b[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return {};
        text += c;
    }
    return text.size() == size ? text : std::string{};
}
void add(std::vector<std::string>& ids, std::string id) { if (!id.empty() && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(std::move(id)); }

// An Xbox 360 program's title ID (XEX2's execution info), an Xbox one's (its certificate).
std::string executableId(const Bytes& b) {
    if (b.size() > 24 && !std::memcmp(b.data(), "XEX2", 4)) {
        const uint32_t count = std::min<uint32_t>(be32(b, 20), 256);
        for (uint32_t i = 0; i < count; ++i)
            if (be32(b, 24 + i * 8) == 0x00040006u) if (const auto id = be32(b, static_cast<size_t>(be32(b, 28 + i * 8)) + 12)) return hex32(id);
    } else if (b.size() > 0x180 && !std::memcmp(b.data(), "XBEH", 4)) {
        const uint32_t base = le32(b, 0x104), certificate = le32(b, 0x118);
        if (certificate > base) if (const auto id = le32(b, static_cast<size_t>(certificate - base) + 8)) return hex32(id);
    }
    return {};
}

// A folder's entry by name, ASCII case ignored (dumps come from systems that never cared).
fs::path within(const fs::path& folder, std::string_view name) {
    std::error_code ec;
    const fs::path exact = folder / fs::path(text_encoding::wideLenient(name));
    if (fs::exists(exact, ec)) return exact;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (ascii_text::equalIgnoreCase(text_encoding::utf8Lenient(it->path().filename().wstring()), name)) return it->path();
    return {};
}
Bytes head(const fs::path& file, size_t size) {
    std::ifstream input(file, std::ios::binary);
    return input ? readAt(input, 0, size) : Bytes{};
}

std::vector<std::string> folderIds(const fs::path& folder) {
    std::vector<std::string> ids;
    for (const char* name : {"default.xex", "default.xbe"}) if (const auto file = within(folder, name); !file.empty()) add(ids, executableId(head(file, 1 << 16)));
    std::vector<fs::path> places{folder};
    for (const char* name : {"PS3_GAME", "sce_sys"}) if (auto inner = within(folder, name); !inner.empty()) places.push_back(inner);
    for (const auto& place : places)
        if (const auto file = within(place, "param.sfo"); !file.empty()) if (const auto info = disc_identity::readParamSfoFile(file)) add(ids, info->title_id);
    if (const auto file = within(folder, "SYSTEM.CNF"); !file.empty()) add(ids, disc_identity::parseSystemCnfId(file_io::readText(file, 4096)));
    return ids;
}

// Where an ISO 9660 image's sector's user data starts: plain, raw 2352-byte (mode 1, mode 2) images.
struct IsoShape { uint32_t stride = 0, skip = 0; };
std::optional<IsoShape> isoShape(std::ifstream& input) {
    for (const IsoShape shape : {IsoShape{2048, 0}, IsoShape{2352, 16}, IsoShape{2352, 24}, IsoShape{2336, 8}}) {
        const auto b = readAt(input, 16ull * shape.stride + shape.skip, 6);
        if (b.size() == 6 && !std::memcmp(b.data() + 1, "CD001", 5)) return shape;
    }
    return {};
}
}

std::string plainId(std::string_view id) {
    std::string out;
    for (char c : id) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out += c;
    }
    return out;
}
bool sameId(std::string_view wanted, std::string_view found) {
    const auto a = plainId(wanted), b = plainId(found);
    return a.size() >= 2 && b.starts_with(a);
}

fs::path dataTrack(const fs::path& path) {
    if (ascii_text::lower(text_encoding::utf8Lenient(path.extension().wstring())) != ".cue") return path;
    const auto sheet = file_io::readTextWithoutBom(path, 256 * 1024);
    fs::path current;
    size_t at = 0;
    while (at < sheet.size()) {
        const auto end = std::min(sheet.find('\n', at), sheet.size());
        const auto line = ascii_text::trim(std::string_view(sheet).substr(at, end - at));
        at = end + 1;
        if (ascii_text::lower(line.substr(0, 5)) == "file ") {
            const auto first = line.find('"'), last = line.rfind('"');
            auto name = first != line.npos && last > first ? line.substr(first + 1, last - first - 1) : ascii_text::trim(line.substr(5, line.rfind(' ') > 5 ? line.rfind(' ') - 5 : line.npos));
            if (const auto slash = name.find_last_of("/\\"); slash != name.npos) name.remove_prefix(slash + 1); // Beside the sheet, wherever it was made.
            current = within(path.parent_path(), name);
        } else if (ascii_text::lower(line.substr(0, 6)) == "track " && ascii_text::lower(line).find("audio") == std::string::npos && !current.empty()) return current;
    }
    return path;
}

bool isoHasFile(const fs::path& image, std::string_view name) {
    std::ifstream input(image, std::ios::binary);
    if (!input) return false;
    const auto shape = isoShape(input);
    if (!shape) return false;
    const auto sector = [&](uint32_t number) { return readAt(input, static_cast<uint64_t>(number) * shape->stride + shape->skip, 2048); };
    const auto volume = sector(16);
    if (volume.size() < 190) return false;
    const uint32_t start = le32(volume, 156 + 2), size = std::min<uint32_t>(le32(volume, 156 + 10), 1 << 20);
    for (uint32_t done = 0; done < size; done += 2048) {
        const auto b = sector(start + done / 2048);
        for (size_t at = 0; at + 33 < b.size() && b[at];) {
            const size_t length = b[at + 32];
            if (at + 33 + length > b.size()) break;
            std::string_view entry(reinterpret_cast<const char*>(b.data() + at + 33), length);
            if (const auto version = entry.find(';'); version != entry.npos) entry = entry.substr(0, version);
            if (ascii_text::equalIgnoreCase(entry, name)) return true;
            at += b[at];
        }
    }
    return false;
}

std::optional<XboxDisc> XboxDisc::open(const fs::path& image) {
    std::ifstream input(image, std::ios::binary);
    if (!input) return {};
    static constexpr std::string_view magic = "MICROSOFT*XBOX*MEDIA";
    std::optional<uint64_t> base;
    for (const uint64_t offset : {0ull, 0xFD90000ull, 0x2080000ull, 0x18300000ull}) {
        const auto b = readAt(input, offset + 0x10000, magic.size());
        if (b.size() == magic.size() && !std::memcmp(b.data(), magic.data(), magic.size())) { base = offset; break; }
    }
    if (!base) return {};
    XboxDisc disc;
    disc.image_ = image;
    struct Table { uint32_t sector, size; std::string prefix; int depth; };
    const auto header = readAt(input, *base + 0x10000 + 0x14, 8);
    std::vector<Table> tables{{le32(header, 0), le32(header, 4), {}, 0}};
    std::set<uint32_t> seen; // A damaged or hostile image may loop.
    while (!tables.empty() && disc.files_.size() < 200000) {
        const auto table = tables.back(); tables.pop_back();
        if (!table.size || table.size > (16u << 20) || table.depth > 24 || !seen.insert(table.sector).second) continue;
        const auto b = readAt(input, *base + static_cast<uint64_t>(table.sector) * 2048, table.size);
        std::vector<uint32_t> nodes{0};
        std::set<uint32_t> visited;
        while (!nodes.empty()) {
            const auto node = nodes.back(); nodes.pop_back();
            const size_t at = static_cast<size_t>(node) * 4;
            if (at + 14 > b.size() || !visited.insert(node).second) continue;
            const uint32_t left = b[at] | b[at + 1] << 8, right = b[at + 2] | b[at + 3] << 8;
            if (left == 0xFFFF) continue; // Padding.
            const size_t length = b[at + 13];
            if (!length || at + 14 + length > b.size()) continue;
            const std::string name(reinterpret_cast<const char*>(b.data() + at + 14), length);
            const bool folder = (b[at + 12] & 0x10) != 0;
            const uint32_t sector = le32(b, at + 4), size = le32(b, at + 8);
            if (const auto path = table.prefix + name; zip_archive::safeName(path)) {
                disc.files_.push_back({path, *base + static_cast<uint64_t>(sector) * 2048, size, folder});
                if (folder) tables.push_back({sector, size, path + '/', table.depth + 1});
            }
            if (left) nodes.push_back(left);
            if (right && right != 0xFFFF) nodes.push_back(right);
        }
    }
    return disc;
}
const XboxDisc::File* XboxDisc::find(std::string_view name) const {
    for (const auto& file : files_) if (!file.folder && ascii_text::equalIgnoreCase(file.path, name)) return &file;
    return nullptr;
}
std::vector<uint8_t> XboxDisc::read(const File& file, size_t limit) const {
    std::ifstream input(image_, std::ios::binary);
    return input ? readAt(input, file.offset, std::min<size_t>(file.size, limit)) : Bytes{};
}
bool XboxDisc::extract(const fs::path& folder, const std::function<bool()>& cancel, const std::function<void(uint64_t, uint64_t)>& progress) const {
    std::ifstream input(image_, std::ios::binary);
    if (!input) return false;
    uint64_t total = 0, done = 0;
    for (const auto& file : files_) if (!file.folder) total += file.size;
    Bytes buffer(1 << 20);
    std::error_code ec;
    for (const auto& file : files_) {
        const auto target = folder / fs::path(text_encoding::wideLenient(file.path));
        if (file.folder) { fs::create_directories(target, ec); if (ec) return false; continue; }
        fs::create_directories(target.parent_path(), ec);
        std::ofstream output(target, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        input.clear(); input.seekg(static_cast<std::streamoff>(file.offset));
        for (uint32_t left = file.size; left;) {
            if (cancel && cancel()) return false;
            const auto part = static_cast<std::streamsize>(std::min<size_t>(left, buffer.size()));
            if (!input.read(reinterpret_cast<char*>(buffer.data()), part) || !output.write(reinterpret_cast<const char*>(buffer.data()), part)) return false;
            left -= static_cast<uint32_t>(part); done += static_cast<uint64_t>(part);
            if (progress) progress(done, total);
        }
    }
    return true;
}

std::vector<std::string> contentIds(const fs::path& picked) {
    if (file_io::isFolder(picked)) return folderIds(picked);
    const auto path = dataTrack(picked);
    std::vector<std::string> ids;
    std::ifstream input(path, std::ios::binary);
    if (!input) return ids;
    const auto b = readAt(input, 0, 0x8100);
    const auto starts = [&](std::string_view magic, size_t at = 0) { return b.size() >= at + magic.size() && !std::memcmp(b.data() + at, magic.data(), magic.size()); };
    if (starts("CON ") || starts("LIVE") || starts("PIRS")) { // Xbox 360 packages: updates, DLC, Arcade games.
        if (const auto id = be32(b, 0x360)) add(ids, hex32(id));
        return ids;
    }
    if (starts("XEX2") || starts("XBEH")) { add(ids, executableId(readAt(input, 0, 1 << 16))); return ids; }
    if (starts(std::string_view("\x7F" "PKG", 4))) { // PlayStation 3 / Vita: "UP0082-NPUB31251_00-…".
        add(ids, printable(b, 0x30 + 7, 9));
        return ids;
    }
    // Nintendo 64: big-endian, byte-swapped and little-endian dumps.
    if (const auto order = be32(b, 0); order == 0x80371240u || order == 0x37804012u || order == 0x40123780u) {
        std::array<uint8_t, 0x40> h{};
        for (size_t i = 0; i < h.size() && b.size() >= h.size(); ++i) h[i] = b[order == 0x80371240u ? i : order == 0x37804012u ? (i ^ 1) : (i ^ 3)];
        const Bytes header(h.begin(), h.end());
        add(ids, printable(header, 0x3B, 4)); add(ids, printable(header, 0x3C, 2));
        return ids;
    }
    // GameCube and Wii: a plain image, inside CISO, WBFS or RVZ / WIA.
    const auto nintendo = [&](size_t at) { return be32(b, at + 0x1C) == 0xC2339F3Du || be32(b, at + 0x18) == 0x5D1C9EA3u; };
    for (const size_t at : {size_t{0}, starts("CISO") ? size_t{0x8000} : size_t{0}, starts("WBFS") ? size_t{0x200} : size_t{0},
                            starts("RVZ\x01") || starts("WIA\x01") ? size_t{0x58} : size_t{0}})
        if (nintendo(at)) { add(ids, printable(b, at, 6)); return ids; }
    if (starts("NCSD", 0x100)) { add(ids, hex64(static_cast<uint64_t>(le32(b, 0x10C)) << 32 | le32(b, 0x108))); return ids; } // 3DS.
    if (starts("NCCH", 0x100)) { add(ids, hex64(static_cast<uint64_t>(le32(b, 0x11C)) << 32 | le32(b, 0x118))); return ids; }
    if (b.size() > 0x160 && b[0x15C] == 0x56 && b[0x15D] == 0xCF) { add(ids, printable(b, 0x0C, 4)); return ids; } // DS: its logo's checksum.
    if (b.size() > 0xC0 && b[0xB2] == 0x96 && b[3] == 0xEA) { add(ids, printable(b, 0xAC, 4)); return ids; } // GBA.
    if (const auto disc = XboxDisc::open(path)) {
        for (const char* name : {"default.xex", "default.xbe"}) if (const auto* file = disc->find(name)) add(ids, executableId(disc->read(*file, 1 << 16)));
        return ids;
    }
    if (const auto info = disc_identity::readIso9660(path)) add(ids, info->title_id);
    return ids;
}
}
