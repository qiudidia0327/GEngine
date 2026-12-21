#include "build/PeSubsystem.h"

#include "platform/FileSystem.h"

#include <cstring>

namespace ge {

namespace {

// IMAGE_DOS_HEADER.e_lfanew lives at offset 0x3C; IMAGE_OPTIONAL_HEADER.Subsystem
// lives at offset 68 (0x44) from the start of the optional header in both PE32
// and PE32+ (the 8-byte ImageBase in PE32+ is balanced by the removed BaseOfData).
constexpr std::size_t kDosELfanewOffset = 0x3C;
constexpr std::size_t kPeSignatureOffset = 0x00; // relative to e_lfanew
constexpr std::size_t kCoffHeaderSize = 20;
constexpr std::size_t kOptionalHeaderOffset = 4 + kCoffHeaderSize; // after "PE\0\0"
constexpr std::size_t kSubsystemOffset = 68;
constexpr uint16_t kOptionalMagicPe32 = 0x10b;
constexpr uint16_t kOptionalMagicPe32Plus = 0x20b;

uint16_t ReadU16(const std::vector<uint8_t>& b, std::size_t off) {
    return static_cast<uint16_t>(b[off] | (static_cast<uint16_t>(b[off + 1]) << 8));
}

uint32_t ReadU32(const std::vector<uint8_t>& b, std::size_t off) {
    return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) |
           (static_cast<uint32_t>(b[off + 3]) << 24);
}

void WriteU16(std::vector<uint8_t>& b, std::size_t off, uint16_t value) {
    b[off] = static_cast<uint8_t>(value & 0xFF);
    b[off + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

// Validates the DOS/PE/optional headers and returns the absolute offset of the
// Subsystem field. Returns false with a reason on any malformed input.
bool LocateSubsystem(const std::vector<uint8_t>& pe, std::size_t& outSubsystemOffset,
                     std::string* outError) {
    if (pe.size() < 0x40) {
        if (outError) *outError = "PE image too small for DOS header";
        return false;
    }
    if (pe[0] != 'M' || pe[1] != 'Z') {
        if (outError) *outError = "not a PE file: missing MZ signature";
        return false;
    }
    const uint32_t e_lfanew = ReadU32(pe, kDosELfanewOffset);
    // Sanity bounds: e_lfanew must point inside the file and leave room for the
    // signature + COFF + optional header up to the subsystem field.
    const std::size_t needed = static_cast<std::size_t>(e_lfanew) + kOptionalHeaderOffset +
                                kSubsystemOffset + sizeof(uint16_t);
    if (e_lfanew == 0 || e_lfanew > pe.size() || needed > pe.size()) {
        if (outError) *outError = "PE header offset out of range";
        return false;
    }
    const std::size_t peSig = static_cast<std::size_t>(e_lfanew) + kPeSignatureOffset;
    if (pe[peSig] != 'P' || pe[peSig + 1] != 'E' || pe[peSig + 2] != 0 || pe[peSig + 3] != 0) {
        if (outError) *outError = "missing PE signature";
        return false;
    }
    const std::size_t opt = peSig + kOptionalHeaderOffset;
    const uint16_t magic = ReadU16(pe, opt);
    if (magic != kOptionalMagicPe32 && magic != kOptionalMagicPe32Plus) {
        if (outError) *outError = "unsupported optional header magic";
        return false;
    }
    outSubsystemOffset = opt + kSubsystemOffset;
    return true;
}

} // namespace

bool ReadPeSubsystem(const std::vector<uint8_t>& pe, uint16_t& outSubsystem,
                     std::string* outError) {
    std::size_t off = 0;
    if (!LocateSubsystem(pe, off, outError)) return false;
    outSubsystem = ReadU16(pe, off);
    return true;
}

bool SetPeSubsystem(std::vector<uint8_t>& pe, uint16_t targetSubsystem,
                    std::string* outError) {
    std::size_t off = 0;
    if (!LocateSubsystem(pe, off, outError)) return false;
    const uint16_t current = ReadU16(pe, off);
    if (current != targetSubsystem) WriteU16(pe, off, targetSubsystem);
    return true;
}

bool PatchPeSubsystemFile(const std::string& path, uint16_t targetSubsystem,
                          std::string* outError) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(path, bytes)) {
        if (outError) *outError = "cannot read executable: " + path;
        return false;
    }
    if (!SetPeSubsystem(bytes, targetSubsystem, outError)) return false;
    if (!fs::WriteBinaryFile(path, bytes)) {
        if (outError) *outError = "cannot write executable: " + path;
        return false;
    }
    return true;
}

} // namespace ge
