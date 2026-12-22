#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ge::editor {

// VeeStudio developer account shared by the desktop welcome hub and the official website.
//
// The website is hosted on static GitHub Pages, so both clients use the same free Abacus
// counter namespace as a tiny shared account directory:
//   g4u_<hash>      -> exists once the account is published (hit/create)
//   g4u_<hash>_m    -> packed profile metadata (name length, role index, project length)
//   g4u_<hash>_0..N -> packed UTF-16 chunks for the display name + project text
// The hash/pass derivation and chunk packing are mirrored 1:1 in website/index.html, which
// lets an account created in GEngine log in on the website (and vice versa).
struct DeveloperProfile {
    bool registered = false;
    bool synced = false;
    std::string name;
    std::string email;
    std::string role;
    int roleIndex = 0;
    std::string project;
    std::string pass;
    std::string registeredAt;
};

struct DeveloperAccountResult {
    bool ok = false;
    bool alreadyExisted = false;
    bool notFound = false;
    int userCount = -1;
    std::string error;
    DeveloperProfile profile;
};

std::string NormalizeDeveloperEmail(const std::string& email);
std::string MakeDeveloperPass(const std::string& email);
bool IsValidEmail(const std::string& email);

// Stable remote directory keys derived from the normalized email address.
std::string DeveloperAccountKey(const std::string& email);      // g4u_<8 hex>
std::string DeveloperAccountMetaKey(const std::string& email);  // g4u_<8 hex>_m

// Pure profile packing helpers (also unit-tested).
uint64_t PackDeveloperProfileMeta(size_t nameUnits, int roleIndex, size_t projectUnits);
std::vector<uint64_t> EncodeDeveloperProfileChunks(const std::string& name, int roleIndex,
                                                   const std::string& project, uint64_t* outMeta);
bool DecodeDeveloperProfileChunks(const std::vector<uint64_t>& chunks, size_t nameUnits,
                                 size_t projectUnits, std::string* outName, std::string* outProject);

// Network operations (blocking; call from explicit user actions only).
DeveloperAccountResult FetchDeveloperAccount(const std::string& email);
DeveloperAccountResult PublishDeveloperAccount(const DeveloperProfile& profile);

} // namespace ge::editor