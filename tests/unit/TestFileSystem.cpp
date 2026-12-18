#include "GE_Test.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"

using namespace ge;

GE_TEST(filesystem, path_helpers) {
    GE_CHECK_EQ(fs::JoinPath("a/b", "c.txt"), std::string("a/b/c.txt"));
    GE_CHECK_EQ(fs::JoinPath("a/b/", "c.txt"), std::string("a/b/c.txt"));
    GE_CHECK_EQ(fs::JoinPath("a", ""), std::string("a"));
    GE_CHECK_EQ(fs::ParentPath("a/b/c.txt"), std::string("a/b"));
    GE_CHECK_EQ(fs::FileName("a/b/c.txt"), std::string("c.txt"));
    GE_CHECK_EQ(fs::Stem("a/b/c.txt"), std::string("c"));
    GE_CHECK_EQ(fs::Extension("a/b/c.txt"), std::string(".txt"));
    GE_CHECK_EQ(fs::Extension("noext"), std::string(""));
    GE_CHECK_EQ(fs::Normalize("a\\b\\c\\"), std::string("a/b/c"));
}

GE_TEST(filesystem, read_write_and_list) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_fs");
    fs::RemoveDirectoryRecursive(dir);
    GE_CHECK(fs::CreateDirectories(dir));

    const std::string textPath = fs::JoinPath(dir, "hello.txt");
    GE_CHECK(fs::WriteTextFile(textPath, "hello GEngine\n"));
    GE_CHECK(fs::Exists(textPath));
    GE_CHECK(fs::IsRegularFile(textPath));
    GE_CHECK_EQ(static_cast<int>(fs::FileSize(textPath)), 14);
    std::string content;
    GE_CHECK(fs::ReadTextFile(textPath, content));
    GE_CHECK_EQ(content, std::string("hello GEngine\n"));

    const std::vector<uint8_t> bytes = {0, 1, 2, 255, 254};
    const std::string binPath = fs::JoinPath(dir, "sub/bin.dat");
    GE_CHECK(fs::WriteBinaryFile(binPath, bytes));
    std::vector<uint8_t> readBack;
    GE_CHECK(fs::ReadBinaryFile(binPath, readBack));
    GE_CHECK_EQ(readBack.size(), bytes.size());
    GE_CHECK_EQ(static_cast<int>(readBack[3]), 255);

    fs::WriteTextFile(fs::JoinPath(dir, "a.gelua"), "print('a')");
    fs::WriteTextFile(fs::JoinPath(dir, "b.gelua"), "print('b')");
    fs::WriteTextFile(fs::JoinPath(dir, "c.txt"), "c");
    const auto all = fs::ListDirectory(dir, true);
    GE_CHECK_EQ(static_cast<int>(all.size()), 5); // hello.txt, sub/bin.dat, a.gelua, b.gelua, c.txt
    const auto lua = fs::ListDirectory(dir, true, ".gelua");
    GE_CHECK_EQ(static_cast<int>(lua.size()), 2);

    GE_CHECK_FALSE(fs::ReadTextFile(fs::JoinPath(dir, "missing.txt"), content));
    GE_CHECK(fs::CopyFile(textPath, fs::JoinPath(dir, "copy.txt")));
    GE_CHECK(fs::Exists(fs::JoinPath(dir, "copy.txt")));
    GE_CHECK(fs::RenameFile(fs::JoinPath(dir, "copy.txt"), fs::JoinPath(dir, "renamed.txt")));
    GE_CHECK(fs::Exists(fs::JoinPath(dir, "renamed.txt")));
    GE_CHECK(fs::RemoveFile(fs::JoinPath(dir, "renamed.txt")));
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(dir, "renamed.txt")));

    GE_CHECK(fs::RemoveDirectoryRecursive(dir));
    GE_CHECK_FALSE(fs::Exists(dir));
}
