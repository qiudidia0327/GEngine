#include "editor/welcome/DeveloperAccount.h"

#include "platform/HttpClient.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ge::editor {

namespace {

constexpr const char* kAbacusBase = "https://abacus.jasoncameron.dev";
constexpr const char* kAbacusNamespace = "veestudio";
constexpr const char* kPublicUserCountKey = "gengine4_users";

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string LowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

uint32_t EmailHash(const std::string& normalizedEmail) {
    uint32_t h = 2166136261u;
    const std::string seed = normalizedEmail + "|veestudio|gengine";
    for (unsigned char c : seed) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::u16string Utf8ToUtf16(const std::string& text) {
    std::u16string out;
    size_t i = 0;
    auto appendCodePoint = [&out](uint32_t cp) {
        if (cp == 0) cp = 0xFFFD;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<char16_t>(cp));
        } else if (cp <= 0x10FFFF) {
            cp -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(0xFFFD));
        }
    };
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        uint32_t cp = 0;
        size_t need = 0;
        if (c < 0x80) {
            cp = c;
            need = 0;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            need = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            need = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            need = 3;
        } else {
            appendCodePoint(0xFFFD);
            ++i;
            continue;
        }
        if (i + need >= text.size()) {
            appendCodePoint(0xFFFD);
            break;
        }
        bool valid = true;
        for (size_t k = 1; k <= need; ++k) {
            const unsigned char cc = static_cast<unsigned char>(text[i + k]);
            if ((cc & 0xC0) != 0x80) {
                valid = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!valid) {
            appendCodePoint(0xFFFD);
            ++i;
            continue;
        }
        appendCodePoint(cp);
        i += need + 1;
    }
    return out;
}

std::string Utf16ToUtf8(const std::u16string& units) {
    std::string out;
    auto appendUtf8 = [&out](uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    };
    for (size_t i = 0; i < units.size(); ++i) {
        uint32_t cp = units[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < units.size()) {
            const uint32_t lo = units[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                ++i;
            }
        }
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        appendUtf8(cp);
    }
    return out;
}

struct CounterResponse {
    bool ok = false;
    bool notFound = false;
    bool transportFailed = false;
    bool rateLimited = false;
    long status = 0;
    uint64_t value = 0;
};

platform::HttpResponse AbacusGet(const std::string& path) {
    platform::HttpRequest req;
    req.method = "GET";
    req.url = std::string(kAbacusBase) + path;
    req.headers["Accept"] = "application/json";
    req.headers["User-Agent"] = "GEngine/4.2.0 (DeveloperAccount)";
    req.connectTimeoutMs = 3500;
    req.sendTimeoutMs = 4000;
    req.receiveTimeoutMs = 4000;
    req.totalTimeoutMs = 7000;
    return platform::HttpSend(req);
}

CounterResponse AbacusCreate(const std::string& key, uint64_t initializer) {
    CounterResponse out;
    const std::string path = "/create/" + std::string(kAbacusNamespace) + "/" + key +
                             "?initializer=" + std::to_string(initializer);
    const platform::HttpResponse resp = AbacusGet(path);
    out.status = resp.status;
    if (!resp.ok) {
        out.transportFailed = true;
        return out;
    }
    if (resp.status == 201 || resp.status == 409) {
        out.ok = true;
        return out;
    }
    if (resp.status == 429) out.rateLimited = true;
    return out;
}

bool ParseCounterValue(const std::string& body, uint64_t* out) {
    if (out == nullptr) return false;
    const nlohmann::json doc = nlohmann::json::parse(body, nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("value")) return false;
    const nlohmann::json& v = doc["value"];
    if (!v.is_number()) return false;
    if (v.is_number_unsigned()) {
        *out = v.get<uint64_t>();
        return true;
    }
    if (v.is_number_integer()) {
        const long long n = v.get<long long>();
        if (n < 0) return false;
        *out = static_cast<uint64_t>(n);
        return true;
    }
    const double d = v.get<double>();
    if (d < 0.0) return false;
    *out = static_cast<uint64_t>(d);
    return true;
}

CounterResponse AbacusGetCounter(const std::string& key) {
    CounterResponse out;
    const std::string path = "/get/" + std::string(kAbacusNamespace) + "/" + key;
    const platform::HttpResponse resp = AbacusGet(path);
    out.status = resp.status;
    if (!resp.ok) {
        out.transportFailed = true;
        return out;
    }
    if (resp.status == 404) {
        out.notFound = true;
        return out;
    }
    if (resp.status == 429) {
        out.rateLimited = true;
        return out;
    }
    if (resp.status != 200) return out;
    if (!ParseCounterValue(resp.body, &out.value)) return out;
    out.ok = true;
    return out;
}

CounterResponse AbacusHit(const std::string& key) {
    CounterResponse out;
    const std::string path = "/hit/" + std::string(kAbacusNamespace) + "/" + key;
    const platform::HttpResponse resp = AbacusGet(path);
    out.status = resp.status;
    if (!resp.ok) {
        out.transportFailed = true;
        return out;
    }
    if (resp.status == 429) {
        out.rateLimited = true;
        return out;
    }
    if (resp.status != 200) return out;
    if (!ParseCounterValue(resp.body, &out.value)) return out;
    out.ok = true;
    return out;
}

std::string CounterErrorSlug(const CounterResponse& r) {
    if (r.transportFailed) return "network";
    if (r.rateLimited) return "rate_limited";
    return "server_" + std::to_string(r.status);
}

std::string ChunkKey(const std::string& keyBase, size_t index) {
    return keyBase + "_" + std::to_string(index);
}

} // namespace

std::string NormalizeDeveloperEmail(const std::string& email) {
    return LowerAscii(Trim(email));
}

std::string MakeDeveloperPass(const std::string& email) {
    const uint32_t h = EmailHash(NormalizeDeveloperEmail(email));
    const unsigned int n = 1000u + (h % 9000u);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "VEE-GE4-%04u", n);
    return std::string(buf);
}

bool IsValidEmail(const std::string& email) {
    const std::string e = NormalizeDeveloperEmail(email);
    const size_t at = e.find('@');
    if (at == std::string::npos || at == 0 || at + 1 >= e.size()) return false;
    const size_t dot = e.find('.', at + 1);
    return dot != std::string::npos && dot + 1 < e.size();
}

std::string DeveloperAccountKey(const std::string& email) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "g4u_%08x", EmailHash(NormalizeDeveloperEmail(email)));
    return std::string(buf);
}

std::string DeveloperAccountMetaKey(const std::string& email) {
    return DeveloperAccountKey(email) + "_m";
}

uint64_t PackDeveloperProfileMeta(size_t nameUnits, int roleIndex, size_t projectUnits) {
    const uint64_t n = static_cast<uint64_t>(std::min<size_t>(nameUnits, 0xFF));
    const uint64_t r = static_cast<uint64_t>(std::clamp(roleIndex, 0, 15));
    const uint64_t p = static_cast<uint64_t>(std::min<size_t>(projectUnits, 0xFF));
    return n | (r << 8) | (p << 12);
}

std::vector<uint64_t> EncodeDeveloperProfileChunks(const std::string& name, int roleIndex,
                                                   const std::string& project, uint64_t* outMeta) {
    const std::u16string nameUnits = Utf8ToUtf16(Trim(name));
    const std::u16string projectUnits = Utf8ToUtf16(Trim(project));
    std::u16string all;
    all.reserve(nameUnits.size() + projectUnits.size());
    all += nameUnits;
    all += projectUnits;
    if (outMeta != nullptr) {
        *outMeta = PackDeveloperProfileMeta(nameUnits.size(), roleIndex, projectUnits.size());
    }
    std::vector<uint64_t> chunks;
    chunks.reserve((all.size() + 2) / 3);
    for (size_t i = 0; i < all.size(); i += 3) {
        uint64_t v = 0;
        for (size_t k = 0; k < 3 && i + k < all.size(); ++k) {
            v |= static_cast<uint64_t>(static_cast<uint16_t>(all[i + k])) << (16 * k);
        }
        chunks.push_back(v);
    }
    return chunks;
}

bool DecodeDeveloperProfileChunks(const std::vector<uint64_t>& chunks, size_t nameUnits,
                                  size_t projectUnits, std::string* outName,
                                  std::string* outProject) {
    std::u16string all;
    all.reserve(chunks.size() * 3);
    for (uint64_t chunk : chunks) {
        for (int k = 0; k < 3; ++k) {
            all.push_back(static_cast<char16_t>((chunk >> (16 * k)) & 0xFFFFu));
        }
    }
    const size_t total = nameUnits + projectUnits;
    if (all.size() < total) return false;
    all.resize(total);
    const std::u16string namePart = all.substr(0, nameUnits);
    const std::u16string projectPart = all.substr(nameUnits, projectUnits);
    if (outName != nullptr) *outName = Trim(Utf16ToUtf8(namePart));
    if (outProject != nullptr) *outProject = Trim(Utf16ToUtf8(projectPart));
    return true;
}

DeveloperAccountResult FetchDeveloperAccount(const std::string& email) {
    DeveloperAccountResult result;
    result.profile.email = NormalizeDeveloperEmail(email);
    if (!IsValidEmail(result.profile.email)) {
        result.error = "invalid_email";
        return result;
    }
    if (!platform::HttpAvailable()) {
        result.error = "http_unavailable";
        return result;
    }
    const std::string key = DeveloperAccountKey(result.profile.email);
    const CounterResponse account = AbacusGetCounter(key);
    if (!account.ok) {
        if (account.notFound) {
            result.notFound = true;
            result.error = "not_found";
        } else {
            result.error = CounterErrorSlug(account);
        }
        return result;
    }

    DeveloperProfile profile;
    profile.registered = true;
    profile.synced = true;
    profile.email = result.profile.email;
    profile.pass = MakeDeveloperPass(profile.email);

    const CounterResponse metaResp = AbacusGetCounter(DeveloperAccountMetaKey(profile.email));
    if (metaResp.ok) {
        const uint64_t meta = metaResp.value;
        const size_t nameUnits = static_cast<size_t>(meta & 0xFFu);
        const int roleIndex = static_cast<int>((meta >> 8) & 0xFu);
        const size_t projectUnits = static_cast<size_t>((meta >> 12) & 0xFFu);
        const size_t totalUnits = nameUnits + projectUnits;
        const size_t chunkCount = (totalUnits + 2) / 3;
        std::vector<uint64_t> chunks;
        chunks.reserve(chunkCount);
        for (size_t i = 0; i < chunkCount; ++i) {
            const CounterResponse chunkResp = AbacusGetCounter(ChunkKey(key, i));
            if (!chunkResp.ok) {
                result.error = chunkResp.notFound ? "incomplete_profile" : CounterErrorSlug(chunkResp);
                return result;
            }
            chunks.push_back(chunkResp.value);
        }
        std::string name;
        std::string project;
        if (!DecodeDeveloperProfileChunks(chunks, nameUnits, projectUnits, &name, &project)) {
            result.error = "incomplete_profile";
            return result;
        }
        profile.name = name;
        profile.project = project;
        profile.roleIndex = std::clamp(roleIndex, 0, 4);
    } else if (metaResp.notFound) {
        // Accounts created before profile chunks existed still resolve to a usable session.
        const size_t at = profile.email.find('@');
        profile.name = at == std::string::npos ? profile.email : profile.email.substr(0, at);
        profile.roleIndex = 0;
    } else {
        result.error = CounterErrorSlug(metaResp);
        return result;
    }
    if (profile.name.empty()) {
        const size_t at = profile.email.find('@');
        profile.name = at == std::string::npos ? profile.email : profile.email.substr(0, at);
    }
    result.ok = true;
    result.profile = profile;
    return result;
}

DeveloperAccountResult PublishDeveloperAccount(const DeveloperProfile& input) {
    DeveloperAccountResult result;
    DeveloperProfile profile = input;
    profile.email = NormalizeDeveloperEmail(profile.email);
    profile.name = Trim(profile.name);
    profile.project = Trim(profile.project);
    profile.roleIndex = std::clamp(profile.roleIndex, 0, 4);
    if (!IsValidEmail(profile.email)) {
        result.error = "invalid_email";
        return result;
    }
    if (profile.name.empty()) {
        result.error = "invalid_name";
        return result;
    }
    if (!platform::HttpAvailable()) {
        result.error = "http_unavailable";
        return result;
    }
    profile.registered = true;
    profile.pass = MakeDeveloperPass(profile.email);
    profile.synced = false;

    const std::string key = DeveloperAccountKey(profile.email);
    uint64_t meta = 0;
    const std::vector<uint64_t> chunks =
        EncodeDeveloperProfileChunks(profile.name, profile.roleIndex, profile.project, &meta);

    auto failWith = [&result](const std::string& slug) {
        result.ok = false;
        result.error = slug;
        return result;
    };

    const CounterResponse metaCreate = AbacusCreate(DeveloperAccountMetaKey(profile.email), meta);
    if (!metaCreate.ok) return failWith(CounterErrorSlug(metaCreate));
    for (size_t i = 0; i < chunks.size(); ++i) {
        const CounterResponse chunkCreate = AbacusCreate(ChunkKey(key, i), chunks[i]);
        if (!chunkCreate.ok) return failWith(CounterErrorSlug(chunkCreate));
    }

    const CounterResponse existing = AbacusGetCounter(key);
    if (existing.ok) {
        result.alreadyExisted = true;
        const DeveloperAccountResult remote = FetchDeveloperAccount(profile.email);
        if (remote.ok) profile = remote.profile;
        profile.synced = true;
        result.ok = true;
        result.profile = profile;
        return result;
    }
    if (!existing.notFound) return failWith(CounterErrorSlug(existing));

    // The account existence key is created last: a partial failure earlier can be retried
    // idempotently because /create returns 409 for keys that already exist.
    const CounterResponse created = AbacusHit(key);
    if (!created.ok) return failWith(CounterErrorSlug(created));
    profile.synced = true;

    const CounterResponse count = AbacusHit(kPublicUserCountKey);
    if (count.ok) result.userCount = static_cast<int>(count.value);

    result.ok = true;
    result.alreadyExisted = false;
    result.profile = profile;
    return result;
}

} // namespace ge::editor