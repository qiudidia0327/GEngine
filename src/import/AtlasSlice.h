#pragma once

// GEngine 4.1 resource import enhancement: sprite-atlas slicing.
// Computes a grid of tile rectangles (with margin/spacing) and writes each slice as a PNG
// plus an <name>.atlas.json metadata file (name / pixel rect / normalized UV).

#include <string>
#include <vector>

namespace ge::import {

struct AtlasSliceRect {
    std::string name;
    int index = 0;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    float u0 = 0.0f; // normalized UV, top-left origin (matches stb_image row order)
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
};

// Pure grid math. tileWidth/tileHeight are the tile size in pixels; margin is the outer
// padding and spacing the gap between tiles. Rects are clamped to [0,width]x[0,height];
// tiles fully outside the image are skipped. Returns one rect per intersecting tile.
std::vector<AtlasSliceRect> ComputeAtlasSlices(int width, int height, int tileWidth, int tileHeight,
                                               int margin, int spacing);

// Loads imageAbsPath (any stb_image-supported format), slices it into outDir/<baseName>_<i>.png
// and writes outDir/<baseName>.atlas.json. Returns the number of slices written (0 on failure).
// outAtlasJsonPath (optional) receives the absolute path of the written metadata file.
// outSlices (optional) receives the computed rects.
int SliceAtlasToFiles(const std::string& imageAbsPath, const std::string& outDir,
                      const std::string& baseName, int tileWidth, int tileHeight, int margin,
                      int spacing, std::string* outAtlasJsonPath = nullptr,
                      std::vector<AtlasSliceRect>* outSlices = nullptr);

} // namespace ge::import
