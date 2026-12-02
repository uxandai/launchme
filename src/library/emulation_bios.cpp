#include "emulation_bios.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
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

const std::vector<Requirement>& requirements() {
    static const std::vector<Requirement> rules = {
        {"psx", L"scph5501.bin / scph5500.bin / scph5502.bin",
         {"scph5501.bin", "scph5500.bin", "scph5502.bin", "scph1001.bin", "scph7001.bin", "psxonpsp660.bin"},
         {"490f666e1afb15b7362b406ed1cea246", "8dd7d5296a650fac7319bce665a6a53c", "32736f17079d0b2b7024407c39bd3050", "924e392ed05558ffdb115408c263dccf"},
         false},
        {"ps2", L"PS2 BIOS (*.bin)",
         {"scph-70012.bin", "scph-70004.bin", "scph-39001.bin", "scph10000.bin", "ps2-0230a-20080220.bin", "ps2-0230e-20080220.bin"},
         {},
         false},
        {"dreamcast", L"dc_boot.bin",
         {"dc_boot.bin", "dc_bios.bin"},
         {"e10c53c2f8b90bab96ead2d368858623"},
         false},
        {"saturn", L"saturn_bios.bin / sega_101.bin / mpr-17933.bin",
         {"saturn_bios.bin", "sega_101.bin", "mpr-17933.bin"},
         {"85ec9ca47d8f6807718151cbcca8b964", "3240872c70984b6cbfda1586cab68dbe"},
         false},
        {"segacd", L"bios_CD_U.bin / bios_CD_E.bin / bios_CD_J.bin",
         {"bios_cd_u.bin", "bios_cd_e.bin", "bios_cd_j.bin"},
         {"2efd74e3232ff260e371b99f84024f7f", "e66fa1dc5820d254611fdcdba0662372", "278a9397d192149e84e820ac621a8edd"},
         false},
        {"nds", L"bios7.bin & bios9.bin",
         {"bios7.bin", "bios9.bin", "firmware.bin"},
         {"df692a80a5b1bc90728bc3dfc76cd948", "a392174eb3e572fed6447e956bde4b25"},
         false},
        {"gba", L"gba_bios.bin",
         {"gba_bios.bin"},
         {"a860e8c0b6d573d191e4ec7db1b1e4f6"},
         true},
        {"pcenginecd", L"syscard3.pce",
         {"syscard3.pce", "syscard3u.pce", "syscard3j.pce"},
         {"38179df8f4ac870017db21ebcbf53114"},
         false},
        {"switch", L"prod.keys",
         {"prod.keys"},
         {},
         false},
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
    const std::string sys = ascii_text::lower(system_folder);
    SystemStatus status;
    for (const auto& rule : requirements()) {
        if (rule.system_folder != sys) continue;
        status.needs_bios = true;
        bool matched = false;
        std::wstring matched_name;
        for (const auto& file : index.files) {
            const std::string name = ascii_text::lower(text_encoding::utf8Lenient(file.path.filename().wstring()));
            const bool by_name = std::find(rule.accepted_names.begin(), rule.accepted_names.end(), name) != rule.accepted_names.end();
            const bool by_md5 = !file.md5.empty() &&
                                std::find(rule.known_md5s.begin(), rule.known_md5s.end(), file.md5) != rule.known_md5s.end();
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

} // namespace emulation_bios
