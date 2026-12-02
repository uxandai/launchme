#include "xbox_runtime.hpp"
#include "../net/json.hpp"
#include "../platform/ascii_text.hpp"
#include "../platform/file_io.hpp"
#include "../platform/hashing.hpp"
#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <fstream>

namespace xbox_runtime {
namespace {

constexpr uint64_t max_component_bytes = 64ull * 1024 * 1024;

bool validHex64(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

std::filesystem::path resolveSystem32(const std::filesystem::path& prefix) {
    std::error_code ec;
    const auto pfx_sys = prefix / "pfx" / "drive_c" / "windows" / "system32";
    if (std::filesystem::is_directory(pfx_sys, ec)) return pfx_sys;
    const auto direct = prefix / "drive_c" / "windows" / "system32";
    if (std::filesystem::is_directory(direct, ec)) return direct;
    // Create pfx/drive_c/windows/system32 by default for Proton compatdata layout.
    return pfx_sys;
}

} // namespace

bool Info::hasFeature(std::string_view f) const {
    return std::find(features.begin(), features.end(), f) != features.end();
}

bool parsePatchJson(std::string_view json_text, Info& out) {
    const auto root = json::parse(json_text);
    if (!root || root->type != json::Value::Type::object) return false;
    if (const auto* feats = root->get("features"); feats && feats->type == json::Value::Type::array) {
        for (const auto& item : feats->elements) {
            if (item.type == json::Value::Type::string && !item.text.empty() && item.text.size() < 80) {
                out.features.push_back(item.text);
            }
        }
    }
    const auto loadCompMap = [&](const json::Value* map_val) {
        if (!map_val || map_val->type != json::Value::Type::object) return;
        for (const auto& [name, sha] : map_val->properties) {
            if (sha.type == json::Value::Type::string && validHex64(sha.text)) {
                out.component_sha256[ascii_text::lower(name)] = ascii_text::lower(sha.text);
            }
        }
    };
    if (const auto* by_arch = root->get("componentsByArch"); by_arch && by_arch->type == json::Value::Type::object) {
        if (const auto* arch_map = by_arch->get(out.pe_arch)) {
            loadCompMap(arch_map);
        } else if (!by_arch->properties.empty()) {
            out.pe_arch = by_arch->properties.begin()->first;
            loadCompMap(&by_arch->properties.begin()->second);
        }
    }
    if (out.component_sha256.empty()) {
        loadCompMap(root->get("components"));
    }
    return true;
}

std::optional<Info> inspect(const std::filesystem::path& proton_root) {
    std::error_code ec;
    if (proton_root.empty()) return std::nullopt;
    if (!std::filesystem::is_regular_file(proton_root / "proton", ec)) return std::nullopt;
    if (!std::filesystem::is_regular_file(proton_root / xgameruntime_rel, ec)) return std::nullopt;
    Info info;
    info.root = proton_root;
    const auto patch_text = file_io::readText(proton_root / patch_file_name, 256 * 1024);
    if (!patch_text.empty()) parsePatchJson(patch_text, info);
    return info;
}

ProvisionResult provisionPrefix(const Info& runtime, const std::filesystem::path& prefix) {
    ProvisionResult res;
    if (runtime.root.empty() || prefix.empty()) {
        res.error = "Invalid runtime or prefix path";
        return res;
    }

    struct Component { const char* file; const char* override_spec; };
    constexpr Component components[] = {{"libnghttp2.dll", "libnghttp2=n"}};

    const auto sys32 = resolveSystem32(prefix);
    std::error_code ec;
    std::filesystem::create_directories(sys32, ec);
    if (ec) {
        res.error = "Could not create system32 directory";
        return res;
    }

    for (const auto& comp : components) {
        const auto src = runtime.root / "files" / "lib" / "wine" / runtime.pe_arch / comp.file;
        if (!std::filesystem::is_regular_file(src, ec)) continue;
        const uint64_t sz = std::filesystem::file_size(src, ec);
        if (ec || sz == 0 || sz > max_component_bytes) {
            res.error = std::string("Invalid component size: ") + comp.file;
            return res;
        }
        const std::string src_sha = hashing::fileHex(hashing::Algorithm::sha256, src);
        if (src_sha.empty()) {
            res.error = std::string("Could not hash component: ") + comp.file;
            return res;
        }
        if (const auto expected = runtime.component_sha256.find(ascii_text::lower(comp.file));
            expected != runtime.component_sha256.end() && expected->second != src_sha) {
            res.error = std::string("SHA-256 mismatch for ") + comp.file;
            return res;
        }

        const auto dst = sys32 / comp.file;
        const auto dst_status = std::filesystem::symlink_status(dst, ec);
        const bool exists_any = !ec && dst_status.type() != std::filesystem::file_type::not_found;
        if (exists_any) {
            const bool is_sym = std::filesystem::is_symlink(dst_status);
            if (!is_sym) {
                const std::string dst_sha = hashing::fileHex(hashing::Algorithm::sha256, dst);
                if (dst_sha == src_sha) {
                    res.dll_overrides.emplace_back(comp.override_spec);
                    continue; // Already identical.
                }
                const auto backup = std::filesystem::path(dst.wstring() + text_encoding::wideLenient(backup_suffix));
                if (!std::filesystem::exists(backup, ec)) {
                    std::filesystem::rename(dst, backup, ec);
                } else {
                    std::filesystem::remove(dst, ec);
                }
            } else {
                // Never write through a symlink to another runtime's DLL.
                std::filesystem::remove(dst, ec);
            }
        }

        if (!std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec) || ec) {
            res.error = std::string("Failed to copy ") + comp.file + " into system32";
            return res;
        }
        res.dll_overrides.emplace_back(comp.override_spec);
    }

    res.ok = true;
    return res;
}

std::map<std::string, std::string> launchEnv(const ProvisionResult& provision) {
    std::map<std::string, std::string> env;
    env["UMU_ID"] = "launchme-xbox";
    env["UMU_USE_STEAM"] = "0";
    if (!provision.dll_overrides.empty()) {
        std::string list;
        for (size_t i = 0; i < provision.dll_overrides.size(); ++i) {
            if (i) list.push_back(';');
            list += provision.dll_overrides[i];
        }
        env["WINEDLLOVERRIDES"] = std::move(list);
    }
    return env;
}

} // namespace xbox_runtime
