#include "platform/FileSystem.h"

#include "log/Logger.h"
#include "core/ErrorCode.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h maps generic file API names to A/W macros; avoid clashing with ge::fs names.
#ifdef CopyFile
#undef CopyFile
#endif
#ifdef CreateDirectory
#undef CreateDirectory
#endif
#ifdef RemoveDirectory
#undef RemoveDirectory
#endif
#ifdef DeleteFile
#undef DeleteFile
#endif
#ifdef MoveFile
#undef MoveFile
#endif
#endif

namespace ge::fs {

namespace fs_std = std::filesystem;

static fs_std::path ToPath(const std::string& p) {
    return fs_std::u8path(p);
}

std::filesystem::path ToNativePath(const std::string& p) {
    return ToPath(p);
}

static std::string FromPath(const fs_std::path& p) {
    return p.generic_u8string();
}

bool Exists(const std::string& path) {
    std::error_code ec;
    return fs_std::exists(ToPath(path), ec);
}

bool IsDirectory(const std::string& path) {
    std::error_code ec;
    return fs_std::is_directory(ToPath(path), ec);
}

bool IsRegularFile(const std::string& path) {
    std::error_code ec;
    return fs_std::is_regular_file(ToPath(path), ec);
}

uint64_t FileSize(const std::string& path) {
    std::error_code ec;
    const auto s = fs_std::file_size(ToPath(path), ec);
    return ec ? 0 : static_cast<uint64_t>(s);
}

int64_t ModifiedTimeMs(const std::string& path) {
#if defined(_WIN32)
    // GetFileAttributesExW gives 100ns FILETIME resolution (std::filesystem on MinGW may
    // truncate to seconds, which breaks fast editor hot-reload detection).
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return 0;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(wpath.c_str(), GetFileExInfoStandard, &data)) return 0;
    ULARGE_INTEGER ull;
    ull.LowPart = data.ftLastWriteTime.dwLowDateTime;
    ull.HighPart = data.ftLastWriteTime.dwHighDateTime;
    // FILETIME: 100ns intervals since 1601-01-01 -> milliseconds since unix epoch.
    return static_cast<int64_t>((ull.QuadPart - 116444736000000000ULL) / 10000ULL);
#else
    std::error_code ec;
    const auto t = fs_std::last_write_time(ToPath(path), ec);
    if (ec) return 0;
    return static_cast<int64_t>(t.time_since_epoch().count());
#endif
}

bool ReadTextFile(const std::string& path, std::string& out) {
    std::ifstream in(ToPath(path), std::ios::binary);
    if (!in.is_open()) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    if (size > 0) {
        in.read(out.data(), size);
        if (!in) return false;
    }
    return true;
}

bool WriteTextFile(const std::string& path, const std::string& content) {
    CreateParentDirectories(path);
    std::ofstream out(ToPath(path), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return out.good();
}

bool ReadBinaryFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream in(ToPath(path), std::ios::binary);
    if (!in.is_open()) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(size));
    if (size > 0) {
        in.read(reinterpret_cast<char*>(out.data()), size);
        if (!in) return false;
    }
    return true;
}

bool WriteBinaryFile(const std::string& path, const uint8_t* data, size_t size) {
    CreateParentDirectories(path);
    std::ofstream out(ToPath(path), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    if (size > 0 && data != nullptr) {
        out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    return out.good();
}

bool WriteBinaryFile(const std::string& path, const std::vector<uint8_t>& data) {
    return WriteBinaryFile(path, data.data(), data.size());
}

std::vector<std::string> ListDirectory(const std::string& path, bool recursive,
                                       const std::string& extensionFilter) {
    std::vector<std::string> result;
    std::error_code ec;
    const fs_std::path root = ToPath(path);
    if (!fs_std::exists(root, ec)) return result;

    auto matches = [&](const fs_std::path& p) {
        if (extensionFilter.empty()) return true;
        return Extension(FromPath(p)) == extensionFilter;
    };

    if (recursive) {
        for (auto it = fs_std::recursive_directory_iterator(root, ec);
             !ec && it != fs_std::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_directory(entryEc)) continue;
            if (matches(it->path())) result.push_back(FromPath(it->path()));
        }
    } else {
        for (auto it = fs_std::directory_iterator(root, ec);
             !ec && it != fs_std::directory_iterator(); it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_directory(entryEc)) continue;
            if (matches(it->path())) result.push_back(FromPath(it->path()));
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<std::string> ListDirectories(const std::string& path, bool recursive) {
    std::vector<std::string> result;
    std::error_code ec;
    const fs_std::path root = ToPath(path);
    if (!fs_std::exists(root, ec)) return result;
    if (recursive) {
        for (auto it = fs_std::recursive_directory_iterator(root, ec);
             !ec && it != fs_std::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_directory(entryEc)) result.push_back(FromPath(it->path()));
        }
    } else {
        for (auto it = fs_std::directory_iterator(root, ec);
             !ec && it != fs_std::directory_iterator(); it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_directory(entryEc)) result.push_back(FromPath(it->path()));
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

bool CreateDirectories(const std::string& path) {
    std::error_code ec;
    if (path.empty()) return true;
    fs_std::create_directories(ToPath(path), ec);
    return !ec || fs_std::is_directory(ToPath(path), ec);
}

bool CreateParentDirectories(const std::string& filePath) {
    const std::string parent = ParentPath(filePath);
    if (parent.empty()) return true;
    return CreateDirectories(parent);
}

bool RemoveFile(const std::string& path) {
    std::error_code ec;
    return fs_std::remove(ToPath(path), ec);
}

bool RemoveDirectoryRecursive(const std::string& path) {
    std::error_code ec;
    fs_std::remove_all(ToPath(path), ec);
    return !ec;
}

bool CopyFile(const std::string& from, const std::string& to, bool overwrite) {
    std::error_code ec;
    CreateParentDirectories(to);
    const bool ok = fs_std::copy_file(ToPath(from), ToPath(to),
                                      overwrite ? fs_std::copy_options::overwrite_existing
                                                : fs_std::copy_options::none,
                                      ec);
    return ok && !ec;
}

bool RenameFile(const std::string& from, const std::string& to) {
    std::error_code ec;
    CreateParentDirectories(to);
    fs_std::rename(ToPath(from), ToPath(to), ec);
    return !ec;
}

std::string Normalize(const std::string& path) {
    std::string p = path;
    std::replace(p.begin(), p.end(), '\\', '/');
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string JoinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return Normalize(b);
    if (b.empty()) return Normalize(a);
    std::string ra = Normalize(a);
    std::string rb = Normalize(b);
    // Absolute b overrides a.
    if (!rb.empty() && (rb[0] == '/' || (rb.size() >= 2 && rb[1] == ':'))) return rb;
    return ra + "/" + rb;
}

std::string ParentPath(const std::string& path) {
    const std::string p = Normalize(path);
    const size_t pos = p.find_last_of('/');
    if (pos == std::string::npos) return std::string();
    if (pos == 0) return "/";
    return p.substr(0, pos);
}

std::string FileName(const std::string& path) {
    const std::string p = Normalize(path);
    const size_t pos = p.find_last_of('/');
    return pos == std::string::npos ? p : p.substr(pos + 1);
}

std::string Stem(const std::string& path) {
    const std::string name = FileName(path);
    const size_t pos = name.find_last_of('.');
    return pos == std::string::npos ? name : name.substr(0, pos);
}

std::string Extension(const std::string& path) {
    const std::string name = FileName(path);
    const size_t pos = name.find_last_of('.');
    if (pos == std::string::npos || pos == 0) return std::string();
    return name.substr(pos);
}

std::string Absolute(const std::string& path) {
    std::error_code ec;
    const auto p = fs_std::absolute(ToPath(path), ec);
    if (ec) return Normalize(path);
    return FromPath(p.lexically_normal());
}

std::string Relative(const std::string& path, const std::string& base) {
    std::error_code ec;
    const auto rel = fs_std::relative(ToPath(path), ToPath(base), ec);
    if (ec) return Normalize(path);
    return FromPath(rel);
}

std::string CurrentWorkingDir() {
    std::error_code ec;
    const auto p = fs_std::current_path(ec);
    if (ec) return ".";
    return FromPath(p);
}

} // namespace ge::fs
