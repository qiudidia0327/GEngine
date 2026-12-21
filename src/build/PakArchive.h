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
//   per entry: uint32 path length (bit 31 = payload is zstd-compressed),
//              path bytes (forward slashes, project-relative),
//              uint64 absolute data offset, uint64 stored data size,
//              [uint64 uncompressed size — only present when the compression flag is set]
//   concatenated file data
// Uncompressed entries are byte-identical to the original GEPAK1 layout; compressed entries set
// the high bit of the path-length field (old readers reject them as an invalid path length, so
// the extension is backward compatible). Compression is optional: it is used when zstd was
// available at build time and only when it actually shrinks an entry.
// Entry paths are validated (no absolute paths, no ".." segments) so extraction can never
// escape the destination directory (path remap safety).
class PakArchive {
public:
    static constexpr uint32_t kFormatVersion = 1;
    static constexpr size_t kMagicSize = 8;
    static constexpr uint32_t kCompressedFlag = 0x80000000u;
    static constexpr uint64_t kMaxUncompressedSize = 512ull * 1024ull * 1024ull;

    struct Entry {
        std::string path;
        uint64_t offset = 0; // stored payload offset
        uint64_t size = 0;   // stored payload size (compressed size when compressed)
        bool compressed = false;
        uint64_t uncompressedSize = 0; // original payload size (== size when not compressed)
    };
    struct FileData {
        std::string path;
        std::string data;
    };
    struct WriteOptions {
        bool compress = false; // zstd-compress entries that shrink (ignored when unsupported)
    };

    static const char* Magic(); // 8 bytes "GEPAK1\r\n"
    // Whether this build can read/write compressed entries (zstd linked in).
    static bool CompressSupported();

    // Validates + normalizes entry paths, sorts by path and writes the archive atomically.
    static bool Write(const std::string& pakPath, const std::vector<FileData>& files,
                      ErrorCode* outError = nullptr);
    static bool Write(const std::string& pakPath, const std::vector<FileData>& files,
                      const WriteOptions& options, ErrorCode* outError = nullptr);
    static bool WriteFromDirectory(const std::string& pakPath, const std::string& rootDir,
                                   const std::vector<std::string>& relativeFiles,
                                   const WriteOptions& options, ErrorCode* outError = nullptr);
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

    // Launch-cache helpers: a ".gepak_stamp" file inside outDir records the pak's
    // "<size>:<mtime_ms>". When it matches, ExtractAllCached skips re-extraction.
    static bool IsCacheUpToDate(const std::string& pakPath, const std::string& outDir);
    static bool ExtractAllCached(const std::string& pakPath, const std::string& outDir,
                                 size_t* outFileCount = nullptr, bool* outExtracted = nullptr,
                                 ErrorCode* outError = nullptr);
};

} // namespace ge