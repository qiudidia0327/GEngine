#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ge::fs {

bool Exists(const std::string& path);
bool IsDirectory(const std::string& path);
bool IsRegularFile(const std::string& path);
uint64_t FileSize(const std::string& path);
// Milliseconds since unix epoch; 0 on failure.
int64_t ModifiedTimeMs(const std::string& path);

bool ReadTextFile(const std::string& path, std::string& out);
bool WriteTextFile(const std::string& path, const std::string& content);
bool ReadBinaryFile(const std::string& path, std::vector<uint8_t>& out);
bool WriteBinaryFile(const std::string& path, const uint8_t* data, size_t size);
bool WriteBinaryFile(const std::string& path, const std::vector<uint8_t>& data);

// Non-recursive or recursive directory listing (returns full paths, sorted).
std::vector<std::string> ListDirectory(const std::string& path, bool recursive = false,
                                       const std::string& extensionFilter = "");
// Subdirectory listing (full paths, sorted).
std::vector<std::string> ListDirectories(const std::string& path, bool recursive = false);

bool CreateDirectories(const std::string& path);
bool CreateParentDirectories(const std::string& filePath);
bool RemoveFile(const std::string& path);
bool RemoveDirectoryRecursive(const std::string& path);
bool CopyFile(const std::string& from, const std::string& to, bool overwrite = true);
bool RenameFile(const std::string& from, const std::string& to);

// Path string helpers (forward slashes internally).
std::string JoinPath(const std::string& a, const std::string& b);
std::string ParentPath(const std::string& path);
std::string FileName(const std::string& path);       // "foo.txt"
std::string Stem(const std::string& path);           // "foo"
std::string Extension(const std::string& path);      // ".txt" (with dot, lower-case not forced)
std::string Normalize(const std::string& path);      // generic slashes, no trailing slash
std::string Absolute(const std::string& path);
std::string Relative(const std::string& path, const std::string& base);
std::string CurrentWorkingDir();

// Converts a UTF-8 engine path to the native std::filesystem path so std::fstream works with
// non-ASCII (e.g. Chinese) Windows paths as well.
std::filesystem::path ToNativePath(const std::string& path);

} // namespace ge::fs
