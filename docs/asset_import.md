# GEngine 4.1 资源导入增强（Asset Import v4）

模块负责人：资源导入增强子模块。对应测试套件 `import4`（`tests/unit/TestImportV4.cpp`）。

## 1. 能力总览

`AssetImport` 在 v2.8.1 的 `Inspect`（只校验、写 `.geimport`）基础上新增真正的导入 API
`AssetImport::Import`：先真实解码/校验，成功后把源文件复制进工程 `assets/` 子目录，
写 `.geimport`，并返回带 `importedTo` 的 `ImportReport`。校验失败时不复制任何半截文件。

| 类型 | 扩展名 | 校验方式 | 默认目标子目录 |
| --- | --- | --- | --- |
| texture | `.png .jpg .jpeg .bmp .tga` | `stbi_load_from_memory` 解码 | `assets/textures/` |
| model | `.obj .gltf .glb` | tinyobjloader / 自研 glTF 2.0 解析 | `assets/models/` |
| audio | `.wav .ogg .mp3 .flac` | miniaudio `ma_decoder_init_memory` 读帧 | `assets/sounds/` |
| font | `.ttf .otf` | TTF/OTF 魔数校验 + 复制 | `assets/fonts/` |
| shader | `.vert .frag .glsl .shader` | 非空文本校验 + 复制 | `assets/shaders/` |
| tilemap | `.tmx .tsx .tmj`，以及 Tiled 特征的 `.json` | XML/JSON 结构校验 + 复制；存在 tilemap 模块时转换 `.getilemap` | `assets/maps/` |
| unknown | 其它扩展名 | 直接 `Error unsupported_format`，不复制 | — |

> `.json` 只有在内容像 Tiled 地图（含 `layers` / `tilesets` / `orientation`）时才判定为
> `tilemap`；普通 JSON 仍为 `unknown`。

## 2. 对外 API

```cpp
namespace ge {

struct ImportReport {
    std::string assetPath;     // 工程相对路径（源在工程外时为原始路径）
    std::string absolutePath;
    std::string type;          // texture|model|audio|font|shader|tilemap|unknown
    bool ok = false;           // 无 Error 即 true
    std::vector<ImportIssue> issues;
    nlohmann::json settings;
    nlohmann::json stats;
    std::string importedTo;    // Import() 成功后的工程相对目标路径；Inspect 或失败时为空
    bool HasErrors() const;
    int Count(ImportSeverity) const;
    nlohmann::json ToJson() const; // 含 "imported_to"
};

class AssetImport {
public:
    // v2.8.1 兼容：只校验，不复制。
    static ImportReport Inspect(const std::string& path, const std::string& projectRoot = "");

    // 真正导入。sourcePath 可为绝对路径或相对 projectRoot 的路径。
    static ImportReport Import(const std::string& sourcePath,
                               const std::string& projectRoot,
                               const nlohmann::json& options = {});

    static std::string SettingsPathFor(const std::string& assetPath); // "<path>.geimport"
    static bool SaveSettings(const ImportReport& report, std::string* outPath = nullptr,
                             ErrorCode* outError = nullptr);
    static bool LoadSettings(const std::string& geimportPath, nlohmann::json& outDoc,
                             ErrorCode* outError = nullptr);
};

} // namespace ge
```

### `Import` options

```jsonc
{
  "dest": "textures/ui",        // 可选：assets/ 下的相对子目录覆盖；允许 "assets/..." 前缀，
                                // 拒绝盘符、前导 '/' 与 ".." 穿越；非法时 Error invalid_dest。
  "overwrite": true,            // 可选：默认 true 覆盖同名文件；false 时自动加 "_1","_2",... 后缀。
  "slice": {                     // 可选：纹理图集切片（仅 texture 生效）。
    "tileWidth": 16,
    "tileHeight": 16,
    "margin": 0,
    "spacing": 0
  }
}
```

- 未显式传 `slice` 时，会尝试读取源文件旁 `.geimport` 中 `settings.slice` 的切片配置。
- 切片产物：`<目标目录>/<文件名去扩展名>_<index>.png` 与 `<文件名去扩展名>.atlas.json`
  （每片含 `name` / `rect{x,y,w,h}` / `uv{u0,v0,u1,v1}`，UV 为左上原点归一化坐标）。
- `stats` 记录：纹理 `width/height/channels`、模型 `vertices/faces/triangles`、
  音频 `sample_rate/channels/frames/duration_sec`、`slices`、`imported_to`、`imported_bytes` 等。
- `.geimport` 写在**源文件旁**（`SettingsPathFor(sourcePath)`），与 v2.8.1 行为一致；
  `ToJson()` 新增 `imported_to` 字段，旧字段（`format_version/asset/type/ok/settings/stats/issues`）不变。

### 重名策略（明确约定）

- `overwrite` 缺省/`true`：目标已存在则覆盖（`fs::CopyFile(..., overwrite=true)`）。
- `overwrite:false`：目标存在时依次尝试 `stem_1.ext`、`stem_2.ext`，直到不存在；
  源与目标为同一路径时跳过复制，直接视为成功。

## 3. glTF 2.0 支持范围（自研轻量加载器）

实现位于 `src/import/GltfLoader.h/.cpp`，同时接入 `ResourceLoaders::DecodeMesh`
（`.gltf/.glb` → `ge::import::LoadGltfMesh`）。

支持：

- `.gltf`：JSON 解析；`buffers` 的 `data:` URI（内置 base64 解码）或相对 gltf 目录的外部 `.bin`；
  `bufferViews`（`byteOffset/byteLength/byteStride`）、`accessors`
  （`SCALAR/VEC2/VEC3`，componentType 5120/5121/5122/5123/5125/5126，`normalized`）；
  `meshes/primitives`（`POSITION/NORMAL/TEXCOORD_0`、`indices`、`mode=4 TRIANGLES`）；
  `nodes` 的 TRS 或 `matrix` 变换烘焙到顶点，多 primitive / 多节点合并为一个 `MeshData`；
  缺少 `NORMAL` 时按三角形面累加生成平滑法线；输出 `vertices/normals/uvs/indices/boundsMin/boundsMax`。
- `.glb`：12 字节头（magic `glTF`、version 2、length）+ JSON chunk（`0x4E4F534A`）/
  BIN chunk（`0x004E4942`），复用同一套解析逻辑。
- 坏文件（魔数错误、版本不符、chunk 越界、JSON 损坏、无三角形）返回 `nullptr` 并
  `GE_ERRORF`，不崩溃；`AssetImport::Import` 据此返回 `gltf_parse_failed` Error 且不复制。

限制（当前不支持）：skins/morphs/动画、Draco/KTX2 压缩、材质与贴图、非 TRIANGLES 图元、
glTF 扩展；`.glb` 中 buffer 0 同时带外部 URI 的罕见组合以 BIN chunk 为准。

## 4. 图集切片

`src/import/AtlasSlice.h/.cpp`：

```cpp
namespace ge::import {
struct AtlasSliceRect { std::string name; int index; int x,y,w,h; float u0,v0,u1,v1; };
std::vector<AtlasSliceRect> ComputeAtlasSlices(
    int width, int height, int tileWidth, int tileHeight, int margin, int spacing);
int SliceAtlasToFiles(const std::string& imageAbsPath, const std::string& outDir,
                      const std::string& baseName, int tileWidth, int tileHeight,
                      int margin, int spacing,
                      std::string* outAtlasJsonPath = nullptr,
                      std::vector<AtlasSliceRect>* outSlices = nullptr);
}
```

网格从 `margin` 起按 `tileWidth+spacing` / `tileHeight+spacing` 步进，越界瓦片跳过，
边缘瓦片按图像边界裁剪；切片 PNG 用 `stb_image_write` 写出（该 TU 使用静态实现，
避免与测试目标的全局实现重复符号）。

## 5. 瓦片地图桥接（与 tilemap 模块 D 并行）

`AssetImport` 对 `.tmx/.tsx/.tmj`（及 Tiled 特征 `.json`）先做结构校验并复制到
`assets/maps/`。当编译期存在 `tilemap/TileMapProject.h`（`__has_include` 保护）时，
调用 tilemap 模块真实 API：

```cpp
ge::TileMapData tileMap;
ge::TileMapData::ImportTiled(copiedTmxAbs, tileMap, &err);
tileMap.SaveToFile("<assets/maps>/<stem>.getilemap", &err);
```

转换成功时 `report.importedTo` 指向 `.getilemap`，`stats.converted=true`；
转换失败仅追加 Warn 并保留复制的原始 Tiled 文件；头文件不存在时仅复制并报告 `type="tilemap"`。

> 说明：任务书预估的 `ge::tilemap::ConvertTiledFileToGetilemap` 在 D 模块落地时实际命名为
> `ge::TileMapData::ImportTiled` + `SaveToFile`（命名空间 `ge`），已按真实头文件适配。

## 6. 资源加载链扩展

- `ResourceType` 新增 `Font = 7` 与 `FontData`（原始 TTF/OTF 字节）；
  `ResourceLoaders::DecodeFont` 做魔数校验，`ResourceManager` 同步/异步/热重载分派均已接入。
- `ResourceManager::TypeFromExtension` 新增：`.gltf/.glb → Mesh`、`.ttf/.otf → Font`、
  `.shader → Shader`；`.bmp/.tga → Texture`、`.mp3/.flac → Audio` 此前已识别。
- miniaudio 0.11 内置 WAV/MP3/FLAC/Vorbis 解码（`MiniaudioImpl.c` 未定义 `MA_NO_*`），
  无需修改共享的 `src/platform/MiniaudioImpl.c`。

## 7. 旧兼容性

- `Inspect` 的分级、`stats/settings` 内容、`SaveSettings/LoadSettings` 路径与 JSON 字段保持不变；
  既有 `packaging.asset_import_wizard_grades_issues_and_writes_geimport` 与 `resource.*` 测试继续通过。
- `ImportReport` 仅新增字段 `importedTo`（`ToJson` 新增 `imported_to`），不改动既有字段语义。

## 8. 构建与测试

- 新增源码由 `cmake/modules/module_import.cmake` 编入 `ge_resource`（GltfLoader/AtlasSlice），
  并让 `ge_build` 链接 `ge_scene` 以解析可选 tilemap 符号；测试文件由 `tests/unit/*.cpp` 自动 glob。
- 单文件快检：
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_check_tu.ps1 -Template build -File src\build\AssetImport.cpp`
- 共享构建 + 单测：
  `powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Tests "import4."`
- 回归：`-Tests "build."` 与 `-Tests "resource."`。
