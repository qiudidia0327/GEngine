# 工具链说明（含无 VS2022 的便携方案）

## 首选：VS2022 + CMake ≥ 3.20

```powershell
cmake -B build_agent -S . -DCMAKE_BUILD_TYPE=Debug -DGE_AGENT_MODE=ON
cmake --build build_agent --config Debug --parallel 2
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1 -SkipBuild
```

## 备选：仓库内便携工具链（`.toolchain/`，已 gitignore）

无需管理员权限、不写注册表、不改系统 PATH/环境变量。脚本探测到以下布局后在**当前进程内**注入 PATH：

```
.toolchain/
├─ py/cmake/data/bin/cmake.exe     # PyPI `cmake` wheel 解包（或 cmake/bin/cmake.exe）
└─ mingw64/
   ├─ bin/g++.exe, gcc.exe, ninja.exe, ld.exe, as.exe ...
   ├─ lib/ include/ ...            # MSYS2 mingw-w64 包解包
```

可选 `.toolchain/env.ps1`（本地文件，不入库）：

```powershell
# 例如国内网络环境给 GitHub 依赖下载加速；默认空 = 官方 GitHub
$env:GE_DEPS_MIRROR = 'https://gh-proxy.com/'
```

### 依赖来源（均为开源许可，详见 third_party/README.md）

- CMake 3.31.6：PyPI 包 `cmake` 的 `win_amd64` wheel（解包即用）。
- MinGW-w64 GCC 16.2 + binutils + headers/crt/winpthreads + isl/mpc/mpfr/gmp + zstd/zlib + ninja：清华 MSYS2 镜像的 `mingw-w64-x86_64-*` 包（`.pkg.tar.zst` 用 `tar.exe` 解包到 `.toolchain/mingw64/`）。
- 构建系统由 `run_tests_isolated.ps1` / `dev_build.ps1` 自动选择：存在 `.toolchain/mingw64` 且无 MSVC 时使用
  `-G Ninja -DCMAKE_C_COMPILER=...gcc.exe -DCMAKE_CXX_COMPILER=...g++.exe`。

## 第三方依赖获取方式

| 依赖 | 版本 | 方式 |
|---|---|---|
| SDL2 | 2.30.12 | FetchContent（tar.gz → `build_agent/_deps`） |
| ImGui (docking) | v1.91.5-docking | FetchContent（阶段 8） |
| ImGuiColorTextEdit | santaclose 维护版固定提交 | FetchContent（阶段 10） |
| Lua | 5.4.7 | FetchContent（阶段 6） |
| sol2 | 3.3.0 | FetchContent（阶段 6） |
| Box2D | 2.4.1 | FetchContent（阶段 5） |
| nlohmann/json、stb_image、tinyobjloader、miniaudio、cpp-httplib、sol2 单头 | 见 third_party/README.md | 直接 vendored 在 `third_party/`，无需联网 |
