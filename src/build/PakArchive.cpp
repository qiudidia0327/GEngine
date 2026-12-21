#include "build/PakArchive.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

#if defined(GE_HAVE_ZSTD) && GE_HAVE_ZSTD
#include "zstd.h"
#endif

namespace ge {

namespace {

const char kPakMagic[8] = {'G', 'E', 'P', 'A', 'K', '1', '\r', '\n'};
const char kStampFileName[] = ".gepak_stamp";
const uint64_t kMinCompressSize = 64; // tiny entries are not worth a compression attempt

void WriteU32(std::ostream& out, uint32_t v) {
    char bytes[4] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF),
                     static_cast<char>((v >> 16) & 0xFF), static_cast<char>((v >> 24) & 0xFF)};
    out.write(bytes, 4);
}

void WriteU64(std::ostream& out, uint64_t v) {
    char bytes[8];
    for (int i = 0; i < 8; ++i) bytes[i] = static_cast<char>((v >> (i * 8)) & 0xFF);
    out.write(bytes, 8);
}

bool ReadU32(std::istream& in, uint32_t& out) {
    unsigned char bytes[4];
    if (!in.read(reinterpret_cast<char*>(bytes), 4)) return false;
    out = static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
          (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
    return true;
}

bool ReadU64(std::istream& in, uint64_t& out) {
    unsigned char bytes[8];
    if (!in.read(reinterpret_cast<char*>(bytes), 8)) return false;
    out = 0;
    for (int i = 0; i < 8; ++i) out |= static_cast<uint64_t>(bytes[i]) << (i * 8);
    return true;
}

bool Fail(ErrorCode* outError, const std::string& message) {
    GE_ERROR("build", ErrorCode::BuildPackageFailed, message);
    if (outError != nullptr) *outError = ErrorCode::BuildPackageFailed;
    return false;
}

bool ValidateHeader(std::istream& in, uint32_t& outCount, uint64_t fileSize, ErrorCode* outError) {
    char magic[8];
    if (!in.read(magic, 8) || std::memcmp(magic, kPakMagic, 8) != 0) {
        return Fail(outError, "Invalid .gepak: bad magic");
    }
    uint32_t version = 0;
    uint32_t count = 0;
    if (!ReadU32(in, version) || !ReadU32(in, count)) {
        return Fail(outError, "Invalid .gepak: truncated header");
    }
    if (version != PakArchive::kFormatVersion) {
        return Fail(outError, "Unsupported .gepak format version " + std::to_string(version));
    }
    if (count > 100000) return Fail(outError, "Invalid .gepak: unreasonable entry count");
    outCount = count;
    (void)fileSize;
    return true;
}

// Reads one entry's stored payload and transparently decompresses zstd entries.
bool ReadEntryPayload(std::istream& in, const PakArchive::Entry& entry, std::string& outData,
                      ErrorCode* outError) {
    std::string stored(static_cast<size_t>(entry.size), '\0');
    in.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
    if (entry.size > 0 && !in.read(&stored[0], static_cast<std::streamsize>(entry.size))) {
        return Fail(outError, "Failed to read .gepak entry '" + entry.path + "'");
    }
    if (!entry.compressed) {
        outData = std::move(stored);
        return true;
    }
#if defined(GE_HAVE_ZSTD) && GE_HAVE_ZSTD
    if (entry.uncompressedSize > PakArchive::kMaxUncompressedSize) {
        return Fail(outError, "Invalid .gepak: entry '" + entry.path + "' is unreasonably large");
    }
    outData.assign(static_cast<size_t>(entry.uncompressedSize), '\0');
    if (entry.uncompressedSize == 0) return true;
    const size_t result = ZSTD_decompress(outData.data(), outData.size(), stored.data(),
                                          stored.size());
    if (ZSTD_isError(result) || result != entry.uncompressedSize) {
        return Fail(outError, "Corrupt compressed .gepak entry '" + entry.path + "'");
    }
    return true;
#else
    (void)in;
    return Fail(outError, "Compressed .gepak entry '" + entry.path +
                              "' requires a build with zstd support");
#endif
}

bool CompressPayload(const std::string& raw, std::string& outStored) {
#if defined(GE_HAVE_ZSTD) && GE_HAVE_ZSTD
    if (raw.size() < kMinCompressSize) return false;
    const size_t bound = ZSTD_compressBound(raw.size());
    std::string buffer(bound, '\0');
    const size_t written = ZSTD_compress(buffer.data(), buffer.size(), raw.data(), raw.size(), 3);
    if (ZSTD_isError(written) || written == 0) return false;
    // Only keep the compressed form when it is meaningfully smaller.
    if (written >= raw.size() - raw.size() / 20) return false;
    buffer.resize(written);
    outStored = std::move(buffer);
    return true;
#else
    (void)raw;
    (void)outStored;
    return false;
#endif
}

std::string StampFor(const std::string& pakPath) {
    return std::to_string(fs::FileSize(pakPath)) + ":" + std::to_string(fs::ModifiedTimeMs(pakPath));
}

} // namespace

const char* PakArchive::Magic() { return kPakMagic; }

bool PakArchive::CompressSupported() {
#if defined(GE_HAVE_ZSTD) && GE_HAVE_ZSTD
    return true;
#else
    return false;
#endif
}

std::string PakArchive::NormalizeEntryPath(const std::string& path) {
    std::string out = fs::Normalize(path);
    while (out.size() >= 2 && out[0] == '.' && out[1] == '/') out.erase(0, 2);
    return out;
}

bool PakArchive::IsValidEntryPath(const std::string& path) {
    if (path.empty()) return false;
    const std::string norm = NormalizeEntryPath(path);
    if (norm.empty() || norm[0] == '/') return false;
    if (norm.size() >= 2 && norm[1] == ':') return false; // drive letter
    size_t start = 0;
    while (start <= norm.size()) {
        const size_t pos = norm.find('/', start);
        const std::string segment =
            pos == std::string::npos ? norm.substr(start) : norm.substr(start, pos - start);
        if (segment.empty() || segment == "." || segment == "..") return false;
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return true;
}

bool PakArchive::Write(const std::string& pakPath, const std::vector<FileData>& files,
                       ErrorCode* outError) {
    return Write(pakPath, files, WriteOptions{}, outError);
}

bool PakArchive::Write(const std::string& pakPath, const std::vector<FileData>& files,
                       const WriteOptions& options, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    std::vector<FileData> sorted;
    sorted.reserve(files.size());
    for (const auto& file : files) {
        if (!IsValidEntryPath(file.path)) {
            return Fail(outError, "Invalid .gepak entry path: '" + file.path + "'");
        }
        sorted.push_back({NormalizeEntryPath(file.path), file.data});
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const FileData& a, const FileData& b) { return a.path < b.path; });
    for (size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i].path == sorted[i - 1].path) {
            return Fail(outError, "Duplicate .gepak entry path: '" + sorted[i].path + "'");
        }
    }

    // Prepare the stored payload of each entry (optionally zstd-compressed).
    struct StoredEntry {
        std::string path;
        std::string payload;
        uint64_t rawSize = 0;
        bool compressed = false;
    };
    std::vector<StoredEntry> stored;
    stored.reserve(sorted.size());
    size_t compressedCount = 0;
    for (auto& file : sorted) {
        StoredEntry entry;
        entry.path = std::move(file.path);
        entry.rawSize = file.data.size();
        if (options.compress) {
            std::string z;
            if (CompressPayload(file.data, z)) {
                entry.payload = std::move(z);
                entry.compressed = true;
                ++compressedCount;
            }
        }
        if (!entry.compressed) entry.payload = std::move(file.data);
        stored.push_back(std::move(entry));
    }

    // Compute header size to obtain absolute data offsets.
    uint64_t headerSize = kMagicSize + 4 + 4;
    for (const auto& entry : stored) {
        headerSize += 4 + entry.path.size() + 8 + 8 + (entry.compressed ? 8 : 0);
    }
    uint64_t offset = headerSize;

    fs::CreateParentDirectories(pakPath);
    std::ofstream out(fs::ToNativePath(pakPath), std::ios::binary | std::ios::trunc);
    if (!out) return Fail(outError, "Cannot open .gepak for writing: " + pakPath);

    out.write(kPakMagic, kMagicSize);
    WriteU32(out, kFormatVersion);
    WriteU32(out, static_cast<uint32_t>(stored.size()));
    for (const auto& entry : stored) {
        uint32_t pathLen = static_cast<uint32_t>(entry.path.size());
        if (entry.compressed) pathLen |= kCompressedFlag;
        WriteU32(out, pathLen);
        out.write(entry.path.data(), static_cast<std::streamsize>(entry.path.size()));
        WriteU64(out, offset);
        WriteU64(out, static_cast<uint64_t>(entry.payload.size()));
        if (entry.compressed) WriteU64(out, entry.rawSize);
        offset += entry.payload.size();
    }
    for (const auto& entry : stored) {
        out.write(entry.payload.data(), static_cast<std::streamsize>(entry.payload.size()));
    }
    if (!out.good()) return Fail(outError, "Failed while writing .gepak: " + pakPath);
    out.close();
    GE_INFOF("build", ErrorCode::Ok,
             "Wrote .gepak '%s' (%d files, %d compressed, %llu bytes)", pakPath.c_str(),
             static_cast<int>(stored.size()), static_cast<int>(compressedCount),
             static_cast<unsigned long long>(offset));
    return true;
}

bool PakArchive::WriteFromDirectory(const std::string& pakPath, const std::string& rootDir,
                                    const std::vector<std::string>& relativeFiles,
                                    ErrorCode* outError) {
    return WriteFromDirectory(pakPath, rootDir, relativeFiles, WriteOptions{}, outError);
}

bool PakArchive::WriteFromDirectory(const std::string& pakPath, const std::string& rootDir,
                                    const std::vector<std::string>& relativeFiles,
                                    const WriteOptions& options, ErrorCode* outError) {
    std::vector<FileData> files;
    files.reserve(relativeFiles.size());
    for (const auto& rel : relativeFiles) {
        const std::string abs = fs::JoinPath(rootDir, rel);
        std::vector<uint8_t> bytes;
        if (!fs::ReadBinaryFile(abs, bytes)) {
            return Fail(outError, "Cannot read file for packaging: " + abs);
        }
        FileData data;
        data.path = NormalizeEntryPath(rel);
        data.data.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        files.push_back(std::move(data));
    }
    return Write(pakPath, files, options, outError);
}

bool PakArchive::ReadIndex(const std::string& pakPath, std::vector<Entry>& outEntries,
                           ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    outEntries.clear();
    std::ifstream in(fs::ToNativePath(pakPath), std::ios::binary);
    if (!in) return Fail(outError, "Cannot open .gepak: " + pakPath);
    in.seekg(0, std::ios::end);
    const uint64_t fileSize = static_cast<uint64_t>(in.tellg());
    in.seekg(0, std::ios::beg);

    uint32_t count = 0;
    if (!ValidateHeader(in, count, fileSize, outError)) return false;
    std::vector<Entry> entries;
    entries.reserve(count);
    std::set<std::string> seen;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t rawPathLen = 0;
        if (!ReadU32(in, rawPathLen)) {
            return Fail(outError, "Invalid .gepak: bad entry path length");
        }
        const bool compressed = (rawPathLen & kCompressedFlag) != 0;
        const uint32_t pathLen = rawPathLen & ~kCompressedFlag;
        if (pathLen == 0 || pathLen > 4096) {
            return Fail(outError, "Invalid .gepak: bad entry path length");
        }
        std::string path(pathLen, '\0');
        if (!in.read(&path[0], static_cast<std::streamsize>(pathLen))) {
            return Fail(outError, "Invalid .gepak: truncated entry path");
        }
        if (!IsValidEntryPath(path)) {
            return Fail(outError, "Invalid .gepak: unsafe entry path '" + path + "'");
        }
        path = NormalizeEntryPath(path);
        if (!seen.insert(path).second) {
            return Fail(outError, "Invalid .gepak: duplicate entry '" + path + "'");
        }
        Entry entry;
        entry.path = std::move(path);
        entry.compressed = compressed;
        if (!ReadU64(in, entry.offset) || !ReadU64(in, entry.size)) {
            return Fail(outError, "Invalid .gepak: truncated entry table");
        }
        if (compressed) {
            if (!ReadU64(in, entry.uncompressedSize) ||
                entry.uncompressedSize > kMaxUncompressedSize) {
                return Fail(outError, "Invalid .gepak: bad uncompressed size for '" + entry.path +
                                          "'");
            }
        } else {
            entry.uncompressedSize = entry.size;
        }
        if (entry.offset > fileSize || entry.size > fileSize - entry.offset) {
            return Fail(outError, "Invalid .gepak: entry '" + entry.path + "' out of bounds");
        }
        entries.push_back(std::move(entry));
    }
    outEntries = std::move(entries);
    return true;
}

bool PakArchive::ReadFile(const std::string& pakPath, const std::string& entryPath,
                          std::string& outData, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    std::vector<Entry> entries;
    if (!ReadIndex(pakPath, entries, outError)) return false;
    const std::string norm = NormalizeEntryPath(entryPath);
    for (const auto& entry : entries) {
        if (entry.path != norm) continue;
        std::ifstream in(fs::ToNativePath(pakPath), std::ios::binary);
        if (!in) return Fail(outError, "Cannot open .gepak: " + pakPath);
        return ReadEntryPayload(in, entry, outData, outError);
    }
    return Fail(outError, "Entry not found in .gepak: '" + entryPath + "'");
}

bool PakArchive::ExtractAll(const std::string& pakPath, const std::string& outDir,
                            size_t* outFileCount, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    if (outFileCount != nullptr) *outFileCount = 0;
    std::vector<Entry> entries;
    if (!ReadIndex(pakPath, entries, outError)) return false;
    fs::CreateDirectories(outDir);

    std::ifstream in(fs::ToNativePath(pakPath), std::ios::binary);
    if (!in) return Fail(outError, "Cannot open .gepak: " + pakPath);
    size_t extracted = 0;
    for (const auto& entry : entries) {
        // Entry paths are validated (relative, no '..'), so JoinPath cannot escape outDir.
        const std::string dest = fs::JoinPath(outDir, entry.path);
        fs::CreateParentDirectories(dest);
        std::string data;
        if (!ReadEntryPayload(in, entry, data, outError)) return false;
        if (!fs::WriteBinaryFile(dest, reinterpret_cast<const uint8_t*>(data.data()), data.size())) {
            return Fail(outError, "Failed to write extracted file: " + dest);
        }
        ++extracted;
    }
    if (outFileCount != nullptr) *outFileCount = extracted;
    return true;
}

bool PakArchive::IsCacheUpToDate(const std::string& pakPath, const std::string& outDir) {
    if (!fs::IsDirectory(outDir)) return false;
    std::string stamp;
    if (!fs::ReadTextFile(fs::JoinPath(outDir, kStampFileName), stamp)) return false;
    return stamp == StampFor(pakPath);
}

bool PakArchive::ExtractAllCached(const std::string& pakPath, const std::string& outDir,
                                  size_t* outFileCount, bool* outExtracted, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    if (outExtracted != nullptr) *outExtracted = false;
    if (outFileCount != nullptr) *outFileCount = 0;
    if (IsCacheUpToDate(pakPath, outDir)) {
        // Extraction directory already mirrors this exact pak; still report the entry count.
        std::vector<Entry> entries;
        if (ReadIndex(pakPath, entries, outError) && outFileCount != nullptr) {
            *outFileCount = entries.size();
        }
        return true;
    }
    fs::RemoveDirectoryRecursive(outDir);
    size_t count = 0;
    if (!ExtractAll(pakPath, outDir, &count, outError)) return false;
    if (!fs::WriteTextFile(fs::JoinPath(outDir, kStampFileName), StampFor(pakPath))) {
        GE_WARN("build", ErrorCode::FileWriteFailed,
                "Could not write .gepak cache stamp; next launch will re-extract");
    }
    if (outFileCount != nullptr) *outFileCount = count;
    if (outExtracted != nullptr) *outExtracted = true;
    return true;
}

} // namespace ge