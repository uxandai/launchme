// macOS' own Trash (storage.hpp): on the item's own volume, with "Put Back" in Finder.
#include "../library/storage.hpp"

#import <Foundation/Foundation.h>

namespace storage {
bool moveToMacTrash(const std::filesystem::path& path) {
    @autoreleasepool {
        NSURL* const url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:std::filesystem::is_directory(path) relativeToURL:nil];
        return url && [NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:nil];
    }
}
}
