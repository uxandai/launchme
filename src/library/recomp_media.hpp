#pragma once
// Recompy: what the player's own copy of a game is. Reads only headers and directory tables (never a
// whole image): Xbox and Xbox 360 discs and packages, PlayStation discs and packages, GameCube, Wii,
// Nintendo 64, DS, 3DS and Game Boy Advance images, and folders unpacked from them.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace recomp {
// The IDs a file or folder carries ("4D5307DF", "SLUS00797", "GZ2E01"); empty: not recognised.
std::vector<std::string> contentIds(const std::filesystem::path& path);
// Letters and digits only, upper case: "SLUS_007.97" and "slus-00797" are one.
std::string plainId(std::string_view id);
bool sameId(std::string_view wanted, std::string_view found); // A shorter `wanted` ("GZ2") stands for every region.

// The disc's first data track for a .cue; the path itself for anything else.
std::filesystem::path dataTrack(const std::filesystem::path& path);
bool isoHasFile(const std::filesystem::path& image, std::string_view name); // ISO 9660, the top folder.

// Xbox / Xbox 360 disc images (XDVDFS), also with the video partition in front.
class XboxDisc {
public:
    struct File { std::string path; uint64_t offset = 0; uint32_t size = 0; bool folder = false; };
    static std::optional<XboxDisc> open(const std::filesystem::path& image);
    const std::vector<File>& files() const { return files_; } // Every file and folder, '/' between names.
    const File* find(std::string_view name) const; // ASCII case ignored.
    std::vector<uint8_t> read(const File& file, size_t limit) const; // Its first bytes.
    bool extract(const std::filesystem::path& folder, const std::function<bool()>& cancel, const std::function<void(uint64_t, uint64_t)>& progress) const;
private:
    std::filesystem::path image_;
    std::vector<File> files_;
};
}
