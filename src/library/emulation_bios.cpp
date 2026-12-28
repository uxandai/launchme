#include "emulation_bios.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/zip_archive.hpp"

#include <algorithm>
#include <deque>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>

namespace emulation_bios {
namespace {

constexpr uint64_t max_bios_bytes = 32ull * 1024 * 1024;
constexpr int max_bios_depth = 3;

std::string pathKey(const std::filesystem::path& p) {
    std::string k = text_encoding::utf8Lenient(p.lexically_normal().wstring());
#ifdef _WIN32
    k = ascii_text::lower(k);
#endif
    return k;
}

bool parseU64(std::string_view s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<uint64_t>(c - '0');
    }
    out = v;
    return true;
}

} // namespace

// What a system needs: files named so, or with a checksum this program knows (Known), whatever their name.
const std::vector<Requirement>& requirements() {
    static const std::vector<Requirement> rules = {
        {"psx", L"scph5501.bin / scph5500.bin / scph5502.bin",
         {"scph5501.bin", "scph5500.bin", "scph5502.bin", "scph1001.bin", "scph7001.bin", "psxonpsp660.bin", "openbios.bin"}, {}, false},
        {"ps2", L"PS2 BIOS (*.bin)",
         {"scph-70012.bin", "scph-70004.bin", "scph-39001.bin", "scph10000.bin", "ps2-0230a-20080220.bin", "ps2-0230e-20080220.bin"}, {}, false},
        {"dreamcast", L"dc_boot.bin", {"dc_boot.bin", "dc_bios.bin"}, {"e10c53c2f8b90bab96ead2d368858623"}, true}, // Flycast has a replacement of its own.
        {"saturn", L"sega_101.bin / mpr-17933.bin", {"saturn_bios.bin", "sega_101.bin", "mpr-17933.bin"}, {}, false},
        {"segacd", L"bios_CD_U.bin / bios_CD_E.bin / bios_CD_J.bin", {"bios_cd_u.bin", "bios_cd_e.bin", "bios_cd_j.bin"}, {}, false},
        {"nds", L"bios7.bin, bios9.bin", {"bios7.bin", "bios9.bin"}, {}, true}, // melonDS starts games without them.
        {"gba", L"gba_bios.bin", {"gba_bios.bin"}, {}, true},
        {"pcenginecd", L"syscard3.pce", {"syscard3.pce", "syscard3u.pce", "syscard3j.pce"},
         {"38179df8f4ac870017db21ebcbf53114", "0754f903b52e3b3342202bdafb13efa5"}, false},
        {"xbox", L"mcpx_1.0.bin", {"mcpx_1.0.bin"}, {"d49c52a4102f6df7bcf8d0617ac475ed"}, false},
        {"xbox", L"Complex_4627v1.03.bin", {"complex_4627v1.03.bin", "complex_4627.bin"}, {"39cee882148a87f93cb440b99dde3ceb"}, false},
        {"amiga", L"kick34005.A500 / kick40068.A1200", {"kick34005.a500", "kick40068.a1200", "kick40063.a600"},
         {"82a21c1890cae844b3df741f2762d48d", "646773759326fbac3b2311fd8c8793ee", "e40a5dfb3d017ba8779faba30cbd1c8e"}, false},
        {"amigacd32", L"kick40060.CD32", {"kick40060.cd32"}, {"5f8924d013dd57a89cf349f4cdedc6b1"}, false},
        {"amigacd32", L"kick40060.CD32.ext", {"kick40060.cd32.ext"}, {"bb72565701b1b6faece07d68ea5da639"}, false},
        {"3do", L"panafz1.bin", {"panafz1.bin", "panafz10.bin", "panafz1j.bin"}, {}, false},
        {"atarilynx", L"lynxboot.img", {"lynxboot.img"}, {}, false},
        {"pcfx", L"pcfx.rom", {"pcfx.rom"}, {}, false},
        {"intellivision", L"exec.bin", {"exec.bin"}, {"62e761035cb657903761800f4437b8af"}, false},
        {"intellivision", L"grom.bin", {"grom.bin"}, {"0cd5946c6473e42e8e4c2137785e427f"}, false},
        {"switch", L"prod.keys", {"prod.keys"}, {}, false},
    };
    return rules;
}

Index loadIndex(const std::filesystem::path& cache_file) {
    Index out;
    const auto text = file_io::readText(cache_file, 2u * 1024 * 1024);
    if (text.empty()) return out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t t1 = line.find('\t');
        const size_t t2 = t1 != std::string::npos ? line.find('\t', t1 + 1) : std::string::npos;
        const size_t t3 = t2 != std::string::npos ? line.find('\t', t2 + 1) : std::string::npos;
        if (t3 == std::string::npos) continue;
        IndexedFile f;
        f.path = std::filesystem::path(text_encoding::wideLenient(line.substr(0, t1)));
        if (!parseU64(std::string_view(line).substr(t1 + 1, t2 - t1 - 1), f.size)) continue;
        if (!parseU64(std::string_view(line).substr(t2 + 1, t3 - t2 - 1), f.mtime)) continue;
        f.md5 = ascii_text::lower(std::string_view(line).substr(t3 + 1));
        out.files.push_back(std::move(f));
    }
    return out;
}

bool saveIndex(const std::filesystem::path& cache_file, const Index& index) {
    std::ostringstream out;
    out << "# launchme bios-index v1\n";
    for (const auto& f : index.files) {
        const std::string p = text_encoding::utf8Lenient(f.path.wstring());
        if (p.empty() || p.find_first_of("\t\r\n") != std::string::npos) continue;
        out << p << '\t' << f.size << '\t' << f.mtime << '\t' << f.md5 << '\n';
    }
    return atomic_file::writeDurable(cache_file, out.str());
}

Index scan(const std::vector<std::filesystem::path>& roots, const Index& previous) {
    std::unordered_map<std::string, const IndexedFile*> prev_map;
    for (const auto& f : previous.files) prev_map.emplace(pathKey(f.path), &f);

    Index out;
    out.roots = roots;
    for (const auto& root : roots) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) continue;
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            if (it.depth() > max_bios_depth) { it.disable_recursion_pending(); continue; }
            if (!it->is_regular_file(ec)) continue;
            const uint64_t sz = it->file_size(ec);
            if (ec || sz == 0 || sz > max_bios_bytes) continue;
            const auto wt = it->last_write_time(ec);
            const uint64_t mtime = ec ? 0 : static_cast<uint64_t>(wt.time_since_epoch().count());
            const std::string key = pathKey(it->path());
            IndexedFile item{it->path(), sz, mtime, {}};
            if (const auto found = prev_map.find(key); found != prev_map.end() &&
                found->second->size == sz && found->second->mtime == mtime && !found->second->md5.empty()) {
                item.md5 = found->second->md5;
            } else {
                item.md5 = hashing::fileHex(hashing::Algorithm::md5, it->path());
            }
            if (!item.md5.empty()) out.files.push_back(std::move(item));
        }
    }
    return out;
}

SystemStatus checkSystem(std::string_view system_folder, const Index& index) {
    std::string sys = ascii_text::lower(system_folder);
    if (sys == "megacd") sys = "segacd"; // The same console by its other name.
    else if (sys == "amiga600" || sys == "amiga1200") sys = "amiga";
    SystemStatus status;
    for (const auto& rule : requirements()) {
        if (rule.system_folder != sys) continue;
        status.needs_bios = true;
        bool matched = false;
        std::wstring matched_name;
        for (const auto& file : index.files) {
            const std::string name = ascii_text::lower(text_encoding::utf8Lenient(file.path.filename().wstring()));
            const bool by_name = std::find(rule.accepted_names.begin(), rule.accepted_names.end(), name) != rule.accepted_names.end();
            // Its own checksums, else any known file of the system.
            const auto* what = rule.known_md5s.empty() && !file.md5.empty() ? identify(file.md5) : nullptr;
            const bool by_md5 = (what && what->system == sys) || (!file.md5.empty() &&
                                std::find(rule.known_md5s.begin(), rule.known_md5s.end(), file.md5) != rule.known_md5s.end());
            // PS2 BIOS dumps come in many regional filenames (4 MiB .bin with scph/ps2/rom in name).
            const bool ps2_heuristic = sys == "ps2" && name.ends_with(".bin") && file.size >= 4000000 && file.size <= 4500000 &&
                                       (name.find("scph") != std::string::npos || name.find("ps2") != std::string::npos || name.find("bios") != std::string::npos);
            if (by_name || by_md5 || ps2_heuristic) {
                matched = true;
                matched_name = file.path.filename().wstring();
                break;
            }
        }
        if (matched) {
            status.found.push_back(std::move(matched_name));
        } else if (rule.optional) {
            status.missing_optional.push_back(rule.display_name);
        } else {
            status.missing_required.push_back(rule.display_name);
            status.ready = false;
        }
    }
    return status;
}

std::string firmwareSystem(const std::filesystem::path& file) {
    if (ascii_text::lower(text_encoding::utf8Lenient(file.extension().wstring())) != ".pup") return {};
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size < 20ull * 1024 * 1024 || size > 600ull * 1024 * 1024) return {};
    std::ifstream input(file, std::ios::binary);
    char head[8]{};
    if (!input.read(head, sizeof(head)) || std::string_view(head, 5) != "SCEUF") return {};
    return head[7] ? "psvita" : "ps3"; // The format's version: 0 in the PS3's files, 1 in the Vita's.
}

Search search(const std::vector<std::filesystem::path>& roots, const std::function<bool()>& cancelled, const std::function<void(size_t)>& progress) {
    constexpr int depth = 7;
    constexpr size_t most = 400000;
    std::set<uint64_t> sizes;
    for (const auto& file : known()) sizes.insert(file.size);
    Search result;
    std::set<std::string_view> have;
    std::set<std::string> visited;
    auto& seen = result.seen;
    const auto stop = [&] { return (cancelled && cancelled()) || seen > most; };
    const auto take = [&](const Known* what, const std::filesystem::path& file, std::string entry) {
        if (what && have.insert(what->md5).second) result.files.push_back({what, file, std::move(entry)});
    };
    for (const auto& root : roots) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) continue;
        // Folder by folder, the nearest first: one that cannot be read is left out and the search goes on beside it
        // (a recursive iterator ends at its first error).
        std::deque<std::pair<std::filesystem::path, int>> folders{{root, 0}};
        while (!folders.empty()) {
            const auto [folder, level] = std::move(folders.front());
            folders.pop_front();
            std::error_code unread;
            for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, unread), end; !unread && it != end; it.increment(unread)) {
                if (stop()) { result.stopped = true; return result; }
                if (++seen % 500 == 0 && progress) progress(seen);
                std::error_code kind;
                if (it->is_symlink(kind)) continue;
#ifdef _MSC_VER
                if (it->symlink_status(kind).type() == std::filesystem::file_type::junction) continue;
#endif
                const auto name = ascii_text::lower(text_encoding::utf8Lenient(it->path().filename().wstring()));
                if (it->is_directory(kind)) {
                    if (level < depth && !name.starts_with(".") && !name.ends_with(".app") && name != "node_modules" && visited.insert(pathKey(it->path())).second)
                        folders.emplace_back(it->path(), level + 1);
                    continue;
                }
                if (!it->is_regular_file(kind)) continue;
                const auto size = it->file_size(kind);
                if (kind) continue;
                if (name.ends_with(".pup")) { if (!firmwareSystem(it->path()).empty()) result.firmware.push_back(it->path()); continue; }
                if (sizes.contains(size)) take(identify(hashing::fileHex(hashing::Algorithm::md5, it->path(), cancelled)), it->path(), {});
                else if (name.ends_with(".zip") && size < 1024ull * 1024 * 1024) { // A pack of them.
                    zip_archive::Reader zip;
                    if (!zip.open(it->path())) continue;
                    const auto& entries = zip.entries();
                    for (size_t i = 0; i < entries.size() && i < 20000 && !stop(); ++i) {
                        if (entries[i].folder || !sizes.contains(entries[i].size)) continue;
                        if (const auto bytes = zip.read(entries[i].name, 16u << 20))
                            take(identify(hashing::bytesHex(hashing::Algorithm::md5, {reinterpret_cast<const uint8_t*>(bytes->data()), bytes->size()})), it->path(), entries[i].name);
                    }
                }
            }
        }
    }
    return result;
}

size_t collect(const std::vector<Owned>& files, const std::filesystem::path& library, const std::vector<Place>& places) {
    size_t placed = 0;
    for (const auto& file : files) {
        if (!file.known) continue;
        const auto name = std::filesystem::path(text_encoding::wideLenient(file.known->name));
        // Read once, checked once more: what is copied is what was recognised.
        std::string bytes;
        if (file.entry.empty()) bytes = file_io::readText(file.file, 16u << 20);
        else {
            zip_archive::Reader zip;
            if (zip.open(file.file)) if (auto read = zip.read(file.entry, 16u << 20)) bytes = std::move(*read);
        }
        if (hashing::bytesHex(hashing::Algorithm::md5, {reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}) != file.known->md5) continue;
        bool good = true;
        const auto put = [&](std::filesystem::path folder) {
            if (folder.empty()) return;
            if (file.known->system == "dreamcast") folder /= L"dc"; // Flycast's own folder in RetroArch's.
            std::error_code ec;
            std::filesystem::create_directories(folder, ec);
            if (std::filesystem::exists(folder / name, ec)) return;
            if (!atomic_file::write(folder / name, bytes)) good = false;
        };
        put(library);
        for (const auto& place : places)
            if (place.systems.empty() || std::find(place.systems.begin(), place.systems.end(), file.known->system) != place.systems.end()) put(place.folder);
        placed += good ? 1 : 0;
    }
    return placed;
}

} // namespace emulation_bios
