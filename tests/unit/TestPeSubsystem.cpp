#include "GE_Test.h"

#include "build/PeSubsystem.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace ge;

namespace {

constexpr uint32_t kELfanew = 0x80;
constexpr std::size_t kOptOffset = kELfanew + 24; // PE signature(4) + COFF(20)
constexpr std::size_t kSubOffset = kOptOffset + 68;

std::vector<uint8_t> MakePe(uint16_t magic, uint16_t subsystem) {
    const std::size_t total = kELfanew + 4 + 20 + 128;
    std::vector<uint8_t> b(total, 0);
    b[0] = 'M';
    b[1] = 'Z';
    b[0x3C] = static_cast<uint8_t>(kELfanew & 0xFF);
    b[0x3D] = static_cast<uint8_t>((kELfanew >> 8) & 0xFF);
    b[0x3E] = static_cast<uint8_t>((kELfanew >> 16) & 0xFF);
    b[0x3F] = static_cast<uint8_t>((kELfanew >> 24) & 0xFF);
    b[kELfanew] = 'P';
    b[kELfanew + 1] = 'E';
    b[kELfanew + 2] = 0;
    b[kELfanew + 3] = 0;
    b[kOptOffset] = static_cast<uint8_t>(magic & 0xFF);
    b[kOptOffset + 1] = static_cast<uint8_t>((magic >> 8) & 0xFF);
    b[kSubOffset] = static_cast<uint8_t>(subsystem & 0xFF);
    b[kSubOffset + 1] = static_cast<uint8_t>((subsystem >> 8) & 0xFF);
    return b;
}

} // namespace

GE_TEST(build, pe_subsystem_patches_console_to_gui_pe32) {
    auto pe = MakePe(0x10b, kPeSubsystemConsole);
    uint16_t read = 0;
    GE_CHECK_TRUE(ReadPeSubsystem(pe, read));
    GE_CHECK_EQ(read, kPeSubsystemConsole);

    std::string err;
    GE_CHECK_TRUE(SetPeSubsystem(pe, kPeSubsystemWindowsGui, &err));
    GE_CHECK_TRUE(ReadPeSubsystem(pe, read));
    GE_CHECK_EQ(read, kPeSubsystemWindowsGui);
}

GE_TEST(build, pe_subsystem_same_offset_for_pe32_plus) {
    auto pe = MakePe(0x20b, kPeSubsystemConsole);
    uint16_t read = 0;
    GE_CHECK_TRUE(ReadPeSubsystem(pe, read));
    GE_CHECK_EQ(read, kPeSubsystemConsole);

    std::string err;
    GE_CHECK_TRUE(SetPeSubsystem(pe, kPeSubsystemWindowsGui, &err));
    GE_CHECK_TRUE(ReadPeSubsystem(pe, read));
    GE_CHECK_EQ(read, kPeSubsystemWindowsGui);
}

GE_TEST(build, pe_subsystem_patch_leaves_other_bytes_intact) {
    auto pe = MakePe(0x10b, kPeSubsystemConsole);
    // Marker bytes outside the subsystem field.
    const std::size_t marker = kOptOffset + 10;
    pe[marker] = 0xAB;
    pe[marker + 1] = 0xCD;
    const uint8_t before0 = pe[kSubOffset + 2];
    const uint8_t before1 = pe[kSubOffset + 3];

    GE_CHECK_TRUE(SetPeSubsystem(pe, kPeSubsystemWindowsGui));
    GE_CHECK_EQ(static_cast<int>(pe[marker]), 0xAB);
    GE_CHECK_EQ(static_cast<int>(pe[marker + 1]), 0xCD);
    GE_CHECK_EQ(static_cast<int>(pe[kSubOffset + 2]), static_cast<int>(before0));
    GE_CHECK_EQ(static_cast<int>(pe[kSubOffset + 3]), static_cast<int>(before1));
}

GE_TEST(build, pe_subsystem_idempotent_when_already_gui) {
    auto pe = MakePe(0x10b, kPeSubsystemWindowsGui);
    std::string err;
    GE_CHECK_TRUE(SetPeSubsystem(pe, kPeSubsystemWindowsGui, &err));
    uint16_t read = 0;
    GE_CHECK_TRUE(ReadPeSubsystem(pe, read));
    GE_CHECK_EQ(read, kPeSubsystemWindowsGui);
}

GE_TEST(build, pe_subsystem_rejects_malformed_images) {
    std::string err;
    {
        std::vector<uint8_t> empty;
        uint16_t v = 0;
        GE_CHECK_FALSE(ReadPeSubsystem(empty, v, &err));
        GE_CHECK_FALSE(SetPeSubsystem(empty, kPeSubsystemWindowsGui, &err));
    }
    {
        auto badMZ = MakePe(0x10b, kPeSubsystemConsole);
        badMZ[0] = 'X';
        uint16_t v = 0;
        GE_CHECK_FALSE(ReadPeSubsystem(badMZ, v, &err));
    }
    {
        auto badSig = MakePe(0x10b, kPeSubsystemConsole);
        badSig[kELfanew] = 'X';
        uint16_t v = 0;
        GE_CHECK_FALSE(ReadPeSubsystem(badSig, v, &err));
    }
    {
        auto badMagic = MakePe(0x1234, kPeSubsystemConsole);
        uint16_t v = 0;
        GE_CHECK_FALSE(ReadPeSubsystem(badMagic, v, &err));
    }
    {
        // e_lfanew points past the end of the buffer.
        auto truncated = MakePe(0x10b, kPeSubsystemConsole);
        truncated[0x3C] = 0xFF;
        truncated[0x3D] = 0xFF;
        truncated[0x3E] = 0x00;
        truncated[0x3F] = 0x00;
        uint16_t v = 0;
        GE_CHECK_FALSE(ReadPeSubsystem(truncated, v, &err));
    }
}
