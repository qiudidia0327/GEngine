#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ge {

// Win32 PE image subsystems (IMAGE_SUBSYSTEM_*).
constexpr uint16_t kPeSubsystemConsole = 3;       // IMAGE_SUBSYSTEM_WINDOWS_CUI
constexpr uint16_t kPeSubsystemWindowsGui = 2;    // IMAGE_SUBSYSTEM_WINDOWS_GUI

// Minimal, side-effect-free parsing of the PE header of a Windows executable.
// Returns true and fills outSubsystem when the buffer is a valid PE32/PE32+ image.
// On failure returns false and (when outError is non-null) a human-readable reason.
bool ReadPeSubsystem(const std::vector<uint8_t>& pe, uint16_t& outSubsystem,
                     std::string* outError = nullptr);

// Rewrites the Subsystem field (OptionalHeader offset 68 for both PE32 and PE32+)
// in the in-memory image. The bytes are modified in place only when the current
// subsystem differs from target; the rest of the file is untouched.
// Returns false for a malformed image; outError carries the reason.
bool SetPeSubsystem(std::vector<uint8_t>& pe, uint16_t targetSubsystem,
                    std::string* outError = nullptr);

// File-level convenience wrapper: reads path, patches, and writes it back.
// Only call this on a packaged copy -- never on the development GERuntime.exe.
bool PatchPeSubsystemFile(const std::string& path, uint16_t targetSubsystem,
                          std::string* outError = nullptr);

} // namespace ge
