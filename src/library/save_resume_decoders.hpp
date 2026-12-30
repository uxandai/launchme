#pragma once
// Generic, read-only, bounded-size save file format decoders used by save_resume's declarative JSON
// game definitions: plain JSON, Easy Save 3, GZip JSON, ZIP+JSON, XML (plain or prefixed), raw
// deflate + Lua table (Balatro), Unreal Engine GVAS/EVAS/VASb, FromSoft BND4 (.sl2), Supergiant
// Hades II SGB1, and Team Cherry AES-256-ECB (.dat). Pure library code; safe on worker threads.
#include "../net/json.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace save_resume::decoders {

struct DecodeOptions {
    // zip_json: alias -> entry glob pattern (e.g. "first" -> "*.1st.ntwtf.json").
    std::map<std::string, std::string> zip_entries;
    // xml: optional root tag to seek to before parsing (handles binary-prefixed XML like KCD2 .whs).
    std::string xml_root_tag;
};

struct DecodedSave {
    json::Value root;                     // Normalized JSON document representing the save.
    std::vector<std::string> zip_names;   // Entry names when decoded from a ZIP container.
    std::string filename;                 // UTF-8 filename (without directory).
    std::string stem;                     // UTF-8 filename without final extension.
    uint64_t saved_at = 0;                // File mtime in Unix seconds.
    uint64_t save_size = 0;               // File size in bytes.
};

// Safe file helpers shared with the catalog engine.
bool isRegularSafeFile(const std::filesystem::path& path, size_t max_bytes);
bool isSafeDirectory(const std::filesystem::path& path);
uint64_t fileUnixTime(const std::filesystem::path& path);
uint64_t fileByteSize(const std::filesystem::path& path);
bool globMatch(std::string_view pattern, std::string_view text);

// Team Cherry AES-256-ECB + .NET BinaryFormatter string codecs.
std::optional<std::string> decryptTeamCherrySave(std::string_view bytes);
std::string encryptTeamCherrySave(std::string_view json_utf8);

// Main dispatcher: decodes `file` according to `format` ("json", "es3", "gzip_json", "zip_json",
// "xml", "deflate_lua", "gvas", "bnd4_elden_ring", "hades2_sgb1", "team_cherry").
std::optional<DecodedSave> decodeFile(std::string_view format,
                                      const std::filesystem::path& file,
                                      const DecodeOptions& options = {});

// Exposed for unit tests.
std::optional<json::Value> parseLuaTable(std::string_view source);
std::optional<json::Value> parseXmlSnippet(std::string_view source, std::string_view root_tag = {});
std::optional<json::Value> parseGvasProperties(std::string_view bytes);
std::optional<std::string> inflateRaw(std::string_view bytes, size_t max_out);
std::optional<std::string> inflateGzip(std::string_view bytes, size_t max_out);
std::string deflateRaw(std::string_view plain);
std::string compressGzip(std::string_view plain);

} // namespace save_resume::decoders
