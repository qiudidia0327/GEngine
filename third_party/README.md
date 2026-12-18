# Third-party dependencies

All third-party libraries are pinned to a specific version. Single-header /
single-file libraries are vendored directly in this directory so builds do not
need network access for them. CMake-based libraries are fetched via
`FetchContent` (see `cmake/Dependencies.cmake`).

| Library | Version | License | Usage in GEngine | Integration |
|---|---|---|---|---|
| SDL2 | 2.30.12 | zlib | Window / input / events (platform) | FetchContent (cmake/Dependencies.cmake) |
| Dear ImGui (docking) | v1.91.5-docking | MIT | Editor UI (stage 8+) | FetchContent (cmake/Dependencies.cmake) |
| ImGuiColorTextEdit (santaclose fork) | commit 264bee49ddc3c789b05d928d09c628649458da47 | MIT | Built-in Lua code editor (stage 10) | FetchContent (cmake/Dependencies.cmake) |
| Lua | 5.4.7 | MIT | Lua scripting runtime (stage 6) | FetchContent (cmake/Dependencies.cmake) |
| sol2 | v3.3.0 | MIT | C++ ↔ Lua binding (stage 6) | FetchContent (cmake/Dependencies.cmake) |
| Box2D | v2.4.1 | MIT | 2D physics (stage 5) | FetchContent (cmake/Dependencies.cmake) |
| nlohmann/json | v3.11.3 | MIT | JSON serialization (.ge* files, AI config) | Vendored single header `third_party/nlohmann/json.hpp` |
| stb_image / stb_image_write | pinned master | Public Domain / MIT | png/jpg texture loading | Vendored `third_party/stb/` |
| tinyobjloader | pinned master | MIT | OBJ model loading | Vendored `third_party/tinyobjloader/tiny_obj_loader.h` |
| miniaudio | pinned master | Public Domain / MIT-0 | ogg/wav audio playback | Vendored `third_party/miniaudio/miniaudio.h` |
| cpp-httplib | v0.18.3 | MIT | Local 127.0.0.1 agent bridge (stage 15) | Vendored `third_party/httplib/httplib.h` |
| WinHTTP | Windows SDK | - | HTTPS client for AI providers (stage 15) | System library (platform layer only) |
