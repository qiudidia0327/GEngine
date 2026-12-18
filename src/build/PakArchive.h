#pragma once

#include "core/ErrorCode.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ge {

// Simple deterministic archive for packaged game assets (.gepak):
//   8  bytes magic "GEPAK1\r\n"
//   4  bytes version (uint32 little-endian, currently 1)
//   4  bytes file count (uint32)
//   per entry: uint32 path length, path bytes (forward slashes, project-relative),
//              uint64 absolute data offset, uint64 data size
//   concatenated file data
// Entry paths are validated (no absolute paths, no ".." segments) so extraction can never
// escape the destination directory (path remap safety).
class PakArchive {
public:
    static constexpr uint32_t kFormatVersion = 1;
    static constexpr size_t kMagicSize = 8;

    struct Entry {
        std::string path;
        uint64_t offset = 0;
        uint64_t size = 0;
    };
    struct FileData {
        std::string path;
        std::string data;
    };

    static const char* Magic(); // 8 bytes "GEPAK1\r\n"

    // Validates + normalizes entry paths, sorts by path and writes the archive atomically.
    static bool Write(const std::string& pakPath, const std::vector<FileData>& files,
                      ErrorCode* outError = nullptr);
    static bool WriteFromDirectory(const std::string& pakPath, const std::string& rootDir,
                                   const std::vector<std::string>& relativeFiles,
                                   ErrorCode* outError = nullptr);

    static bool IsValidEntryPath(const std::string& path);
    static std::string NormalizeEntryPath(const std::string& path);

    static bool ReadIndex(const std::string& pakPath, std::vector<Entry>& outEntries,
                          ErrorCode* outError = nullptr);
    static bool ReadFile(const std::string& pakPath, const std::string& entryPath,
                         std::string& outData, ErrorCode* outError = nullptr);
    // Extracts every entry below outDir (creating directories). Returns file count.
    static bool ExtractAll(const std::string& pakPath, const std::string& outDir,
                           size_t* outFileCount = nullptr, ErrorCode* outError = nullptr);
};

} // namespace ge
