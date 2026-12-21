#include "render/RuntimeTextFont.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#include <algorithm>
#include <cstring>

namespace ge {

namespace {

uint32_t DecodeUtf8(const std::string& text, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x80) {
        ++i;
        return c;
    }
    int len = 1;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        len = 2;
        cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        len = 3;
        cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        len = 4;
        cp = c & 0x07;
    } else {
        ++i;
        return '?';
    }
    for (int k = 1; k < len && i + k < text.size(); ++k) {
        const unsigned char next = static_cast<unsigned char>(text[i + k]);
        if ((next & 0xC0) != 0x80) break;
        cp = (cp << 6) | (next & 0x3F);
    }
    i += len;
    return cp;
}

} // namespace

RuntimeTextFont& RuntimeTextFont::Get() {
    static RuntimeTextFont instance;
    return instance;
}

bool RuntimeTextFont::Initialize() {
    if (m_initialized) return m_available;
    m_initialized = true;
    if (LoadFont()) {
        m_pixels.assign(static_cast<size_t>(m_width) * m_height * 4, 0);
        m_available = true;
        GE_INFO("render", ErrorCode::Ok, "Runtime CJK font initialized");
    } else {
        GE_WARN("render", ErrorCode::ResourceLoadFailed,
                "No CJK runtime font found; non-ASCII HUD glyphs will be skipped");
    }
    return m_available;
}

bool RuntimeTextFont::LoadFont() {
    std::vector<std::string> candidates;
    const std::string assetsFont = fs::JoinPath(paths::AssetsDir(), "fonts");
    candidates.push_back(fs::JoinPath(assetsFont, "NotoSansSC-Regular.otf"));
    candidates.push_back(fs::JoinPath(assetsFont, "NotoSansSC-Regular.ttf"));
    candidates.push_back(fs::JoinPath(assetsFont, "SourceHanSansSC-Regular.otf"));
#if defined(_WIN32)
    candidates.push_back("C:/Windows/Fonts/msyh.ttc");
    candidates.push_back("C:/Windows/Fonts/msyh.ttf");
    candidates.push_back("C:/Windows/Fonts/simhei.ttf");
    candidates.push_back("C:/Windows/Fonts/simsun.ttc");
#elif defined(__APPLE__)
    candidates.push_back("/System/Library/Fonts/PingFang.ttc");
    candidates.push_back("/System/Library/Fonts/STHeiti Light.ttc");
#else
    candidates.push_back("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc");
    candidates.push_back("/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc");
    candidates.push_back("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc");
#endif

    for (const std::string& path : candidates) {
        std::vector<uint8_t> data;
        if (!fs::ReadBinaryFile(path, data) || data.size() < 128) continue;
        stbtt_fontinfo* font = new stbtt_fontinfo();
        if (stbtt_InitFont(font, data.data(), 0) != 0) {
            m_fontData = std::move(data);
            m_font = font;
            GE_INFOF("render", ErrorCode::Ok, "Using runtime CJK font: %s", path.c_str());
            return true;
        }
        delete font;
    }
    return false;
}

void RuntimeTextFont::ResetAtlas() {
    m_glyphs.clear();
    std::fill(m_pixels.begin(), m_pixels.end(), 0);
    m_packX = 2;
    m_packY = 2;
    m_rowHeight = 0;
    ++m_version;
}

bool RuntimeTextFont::PackGlyph(int w, int h, int& x, int& y) {
    const int pad = 2;
    if (m_packX + w + pad > m_width) {
        m_packX = pad;
        m_packY += m_rowHeight + pad;
        m_rowHeight = 0;
    }
    if (m_packY + h + pad > m_height) return false;
    x = m_packX;
    y = m_packY;
    m_packX += w + pad;
    m_rowHeight = std::max(m_rowHeight, h + pad);
    return true;
}

const RuntimeGlyph& RuntimeTextFont::GetGlyph(uint32_t codepoint, float pixelHeight) {
    static const RuntimeGlyph kEmpty;
    if (!Initialize() || m_font == nullptr || pixelHeight <= 0.0f) return kEmpty;

    const uint32_t sizeQ = static_cast<uint32_t>(std::lround(pixelHeight * 4.0f));
    Key key{codepoint, sizeQ};
    auto found = m_glyphs.find(key);
    if (found != m_glyphs.end()) return found->second;

    stbtt_fontinfo* font = static_cast<stbtt_fontinfo*>(m_font);
    const float scale = stbtt_ScaleForPixelHeight(font, pixelHeight);
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(font, &ascent, &descent, &lineGap);
    const float baseline = ascent * scale;

    int advance = 0, leftBearing = 0;
    stbtt_GetCodepointHMetrics(font, static_cast<int>(codepoint), &advance, &leftBearing);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBitmapBox(font, static_cast<int>(codepoint), scale, scale, &x0, &y0,
                                 &x1, &y1);
    const int w = std::max(0, x1 - x0);
    const int h = std::max(0, y1 - y0);

    RuntimeGlyph glyph;
    glyph.advance = advance * scale;
    glyph.x = leftBearing * scale;
    // stbtt_GetCodepointBitmapBox already returns pixel coordinates after scale.
    // Pen y is the top of the line; ascent gives the baseline offset.
    glyph.y = baseline + static_cast<float>(y0);
    glyph.w = static_cast<float>(w);
    glyph.h = static_cast<float>(h);

    if (w > 0 && h > 0) {
        int packX = 0, packY = 0;
        if (!PackGlyph(w, h, packX, packY)) {
            ResetAtlas();
            if (!PackGlyph(w, h, packX, packY)) return kEmpty;
        }
        std::vector<uint8_t> bitmap(static_cast<size_t>(w) * h, 0);
        stbtt_MakeCodepointBitmap(font, bitmap.data(), w, h, w, scale, scale,
                                  static_cast<int>(codepoint));
        const int originX = packX + 1;
        const int originY = packY + 1;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const uint8_t alpha = bitmap[static_cast<size_t>(y) * w + x];
                uint8_t* dst =
                    &m_pixels[(static_cast<size_t>(originY + y) * m_width + originX + x) * 4];
                dst[0] = 255;
                dst[1] = 255;
                dst[2] = 255;
                dst[3] = alpha;
            }
        }
        glyph.valid = true;
        glyph.u0 = static_cast<float>(originX) / m_width;
        glyph.v0 = static_cast<float>(originY) / m_height;
        glyph.u1 = static_cast<float>(originX + w) / m_width;
        glyph.v1 = static_cast<float>(originY + h) / m_height;
        ++m_version;
    }

    auto [it, inserted] = m_glyphs.emplace(key, glyph);
    return it->second;
}

float RuntimeTextFont::Measure(const std::string& utf8, float pixelHeight) {
    const float size = pixelHeight > 0.0f ? pixelHeight : 24.0f;
    float width = 0.0f;
    size_t i = 0;
    while (i < utf8.size()) {
        const uint32_t cp = DecodeUtf8(utf8, i);
        if (cp == '\n') continue;
        if (cp < 128) {
            width += 0.75f * size;
        } else {
            width += GetGlyph(cp, size).advance;
        }
    }
    return width;
}

} // namespace ge