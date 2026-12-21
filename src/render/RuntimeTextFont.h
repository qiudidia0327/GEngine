#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

// One rasterized glyph in the shared runtime HUD atlas. Coordinates are in pixels
// relative to the top-left of the requested text line; advance is the pen step.
struct RuntimeGlyph {
    bool valid = false;
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    float advance = 0.0f;
};

// Dynamic CJK-capable font cache used by the runtime HUD. The atlas is a fixed
// RGBA8 shelf; glyphs are rasterized on demand and the renderer uploads the
// whole atlas when Version() changes.
class RuntimeTextFont {
public:
    static RuntimeTextFont& Get();

    bool Initialize();
    const RuntimeGlyph& GetGlyph(uint32_t codepoint, float pixelHeight);
    float Measure(const std::string& utf8, float pixelHeight);

    int Width() const { return m_width; }
    int Height() const { return m_height; }
    const std::vector<uint8_t>& Pixels() const { return m_pixels; }
    uint64_t Version() const { return m_version; }

private:
    RuntimeTextFont() = default;
    bool LoadFont();
    void ResetAtlas();
    bool PackGlyph(int w, int h, int& x, int& y);

    bool m_initialized = false;
    bool m_available = false;
    std::vector<uint8_t> m_fontData;
    void* m_font = nullptr; // stbtt_fontinfo; kept opaque to avoid exposing stb in headers

    int m_width = 1024;
    int m_height = 1024;
    std::vector<uint8_t> m_pixels;
    int m_packX = 2;
    int m_packY = 2;
    int m_rowHeight = 0;
    uint64_t m_version = 1;

    struct Key {
        uint32_t codepoint;
        uint32_t sizeQ;
        bool operator==(const Key& other) const {
            return codepoint == other.codepoint && sizeQ == other.sizeQ;
        }
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            return static_cast<size_t>(k.codepoint) * 1000003ULL ^
                   static_cast<size_t>(k.sizeQ);
        }
    };
    std::unordered_map<Key, RuntimeGlyph, KeyHash> m_glyphs;
};

} // namespace ge