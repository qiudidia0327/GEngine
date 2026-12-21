// Sprite-atlas slicing: grid rect math + PNG slice output + .atlas.json metadata.
// stb_image implementation lives in ResourceLoaders.cpp (global); here we only declare it.
#include "import/AtlasSlice.h"

#include "platform/FileSystem.h"
#include "stb/stb_image.h"

// Private (static) stb_image_write implementation: tests/unit/StbImageWriteImpl.cpp already
// provides a global implementation for GEEditor, so a global one here would collide at link.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb/stb_image_write.h"
#pragma GCC diagnostic pop

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ge::import {

std::vector<AtlasSliceRect> ComputeAtlasSlices(int width, int height, int tileWidth, int tileHeight,
                                               int margin, int spacing) {
    std::vector<AtlasSliceRect> rects;
    if (width <= 0 || height <= 0 || tileWidth <= 0 || tileHeight <= 0) return rects;
    margin = std::max(0, margin);
    spacing = std::max(0, spacing);

    int index = 0;
    for (int y = margin; y < height; y += tileHeight + spacing) {
        for (int x = margin; x < width; x += tileWidth + spacing) {
            int rx = x;
            int ry = y;
            int rw = tileWidth;
            int rh = tileHeight;
            if (rx + rw > width) rw = width - rx;
            if (ry + rh > height) rh = height - ry;
            if (rw <= 0 || rh <= 0) continue;

            AtlasSliceRect r;
            r.index = index++;
            r.x = rx;
            r.y = ry;
            r.w = rw;
            r.h = rh;
            r.u0 = static_cast<float>(rx) / static_cast<float>(width);
            r.v0 = static_cast<float>(ry) / static_cast<float>(height);
            r.u1 = static_cast<float>(rx + rw) / static_cast<float>(width);
            r.v1 = static_cast<float>(ry + rh) / static_cast<float>(height);
            r.name = "slice_" + std::to_string(r.index);
            rects.push_back(r);
        }
    }
    return rects;
}

int SliceAtlasToFiles(const std::string& imageAbsPath, const std::string& outDir,
                       const std::string& baseName, int tileWidth, int tileHeight, int margin,
                       int spacing, std::string* outAtlasJsonPath,
                       std::vector<AtlasSliceRect>* outSlices) {
    if (imageAbsPath.empty() || outDir.empty() || tileWidth <= 0 || tileHeight <= 0) return 0;

    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load(imageAbsPath.c_str(), &width, &height, &channels, 4);
    if (pixels == nullptr || width <= 0 || height <= 0) return 0;

    const std::vector<AtlasSliceRect> rects =
        ComputeAtlasSlices(width, height, tileWidth, tileHeight, margin, spacing);
    if (rects.empty()) {
        stbi_image_free(pixels);
        return 0;
    }

    fs::CreateDirectories(outDir);
    const std::string safeBase = baseName.empty() ? "atlas" : baseName;
    const size_t srcRowBytes = static_cast<size_t>(width) * 4;

    nlohmann::json atlasJson;
    atlasJson["format_version"] = 1;
    atlasJson["name"] = safeBase;
    atlasJson["image_width"] = width;
    atlasJson["image_height"] = height;
    atlasJson["tile_width"] = tileWidth;
    atlasJson["tile_height"] = tileHeight;
    atlasJson["margin"] = margin;
    atlasJson["spacing"] = spacing;
    atlasJson["slices"] = nlohmann::json::array();

    int written = 0;
    for (const AtlasSliceRect& r : rects) {
        const std::string sliceName = safeBase + "_" + std::to_string(r.index);
        const std::string fileName = sliceName + ".png";
        const std::string outPath = fs::JoinPath(outDir, fileName);

        std::vector<uint8_t> tile(static_cast<size_t>(r.w) * r.h * 4);
        for (int row = 0; row < r.h; ++row) {
            const uint8_t* src =
                pixels + static_cast<size_t>(r.y + row) * srcRowBytes + static_cast<size_t>(r.x) * 4;
            uint8_t* dst = tile.data() + static_cast<size_t>(row) * r.w * 4;
            std::memcpy(dst, src, static_cast<size_t>(r.w) * 4);
        }
        if (stbi_write_png(outPath.c_str(), r.w, r.h, 4, tile.data(), r.w * 4) == 0) continue;
        ++written;

        AtlasSliceRect named = r;
        named.name = sliceName;
        if (outSlices != nullptr) outSlices->push_back(named);

        atlasJson["slices"].push_back(
            {{"name", sliceName},
             {"index", r.index},
             {"file", fileName},
             {"rect", {{"x", r.x}, {"y", r.y}, {"w", r.w}, {"h", r.h}}},
             {"uv", {{"u0", r.u0}, {"v0", r.v0}, {"u1", r.u1}, {"v1", r.v1}}}});
    }

    const std::string atlasPath = fs::JoinPath(outDir, safeBase + ".atlas.json");
    if (!fs::WriteTextFile(atlasPath, atlasJson.dump(2) + "\n")) {
        stbi_image_free(pixels);
        return 0;
    }
    if (outAtlasJsonPath != nullptr) *outAtlasJsonPath = atlasPath;

    stbi_image_free(pixels);
    return written;
}

} // namespace ge::import
