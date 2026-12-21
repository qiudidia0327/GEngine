#pragma once

#include <string>

namespace ge {

// Writes an RGBA8 image to a PNG file (stb_image_write). `rgba` is 32-bit RGBA in memory order;
// when `flipY` is true the rows are treated as bottom-up (OpenGL framebuffer order) and flipped
// so the saved PNG has row 0 at the top. Returns false when encoding/writing fails.
bool WritePngRGBA(const std::string& path, int width, int height, const unsigned char* rgba,
                  bool flipY);

} // namespace ge