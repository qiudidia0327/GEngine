#include "platform/ImageWrite.h"

#include <vector>

// STB_IMAGE_WRITE_STATIC keeps the encoder private to this translation unit: the editor test
// target links its own STB_IMAGE_WRITE_IMPLEMENTATION (tests/unit/StbImageWriteImpl.cpp), so a
// global implementation here would collide at link time.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb/stb_image_write.h"
#pragma GCC diagnostic pop

namespace ge {

bool WritePngRGBA(const std::string& path, int width, int height, const unsigned char* rgba,
                  bool flipY) {
    if (path.empty() || width <= 0 || height <= 0 || rgba == nullptr) return false;
    if (!flipY) {
        return stbi_write_png(path.c_str(), width, height, 4, rgba, width * 4) != 0;
    }
    std::vector<unsigned char> flipped(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        const unsigned char* src = rgba + static_cast<size_t>(height - 1 - y) * rowBytes;
        unsigned char* dst = flipped.data() + static_cast<size_t>(y) * rowBytes;
        for (size_t i = 0; i < rowBytes; ++i) dst[i] = src[i];
    }
    return stbi_write_png(path.c_str(), width, height, 4, flipped.data(), width * 4) != 0;
}

} // namespace ge