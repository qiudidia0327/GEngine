# 打包导出与独立运行时（阶段16）

阶段 16 提供：`.gebuild` 导出配置、`.gepak` 资源归档、`BuildPipeline` 一键导出、独立
`GERuntime` 可执行目标（不包含 editor / ImGui / AI 代码），以及路径重映射与日志校验。

## 1. 目标与依赖边界

- `GEEditor`：编辑器（shell/panel/scene/blueprint/code editor/AI panel）+ 测试。
- `GERuntime`：独立运行时可执行文件（`src/runtime/main_runtime.cpp`），链接
  `ge_core ge_resource ge_audio ge_scene ge_scripting ge_blueprint ge_build`；
  **不链接 `ge_editor` / `ge_imgui` / `ge_ai`**，因此打包产物不含编辑器 UI 与 AI 模块。
- `ge_build`：`BuildConfig`、`PakArchive`、`BuildPipeline`、`AssetImport`、`UpdateChecker`
  （依赖 `ge_core ge_resource`；`geresource` 提供 stb_image/tinyobjloader/miniaudio 解码实现）。
- CMake 中 `add_dependencies(GEEditor GERuntime)`，构建 `GEEditor` 时会同时产出同目录的
  `GERuntime(.exe)`，供导出与测试使用。`GERuntime` 在 MinGW 构建下会自动把所需的
  `libstdc++-6.dll`、`libgcc_s_seh-1.dll`、`libwinpthread-1.dll` 复制到导出目录，保证导出文件夹可独立运行。

## 2. `.gebuild` 配置（`format_version = 1`）

```json
{
  "format_version": 1,
  "name": "My Game",
  "start_scene": "assets/scenes/main.gescene",
  "output_dir": "dist/My_Game",
  "executable_name": "My_Game",
  "verify_run": true
}
```

| 字段 | 说明 |
|---|---|
| `name` | 游戏显示名（非空） |
| `start_scene` | 起始场景，工程内相对路径（必须存在且位于工程根内） |
| `output_dir` | 输出目录；相对路径相对工程根，也可写绝对路径；默认 `dist/<executable_name>` |
| `executable_name` | 可执行文件名（自动清洗：保留字母数字 `_-.`，空格转 `_`，去掉首尾 `_`/`.`，空则 `Game`） |
| `verify_run` | 导出后是否隐藏运行导出 exe 做 `--headless --smoke` 校验（默认 true） |

- 解析错误 / 字段类型错误 / `format_version` 过高 → `BuildConfigInvalid=8001`。
- `BuildConfig::LoadFromFile/SaveToFile` 可从文件读写；CLI 与编辑器导出共用同一结构。
- `BuildPipeline::DefaultConfigForProject(projectRoot, gameName)` 会从 `project.geproj` 读取工程名与 `start_scene`。

## 3. `.gepak` 归档格式（`PakArchive`）

二进制布局（小端）：

```
8  bytes  magic  "GEPAK1\r\n"
4  bytes  version = 1 (uint32)
4  bytes  file_count (uint32)
per entry:
  4  bytes   path_len (uint32)
  N  bytes   path (UTF-8, 正斜杠, 工程相对路径, 按路径排序)
  8  bytes   data_offset (uint64, 文件内绝对偏移)
  8  bytes   data_size (uint64)
data blobs (按 entry 顺序连续存放)
```

- **路径安全**：`PakArchive::Write` 与 `ReadIndex` 均校验条目路径（拒绝空路径、绝对路径、盘符、
  `.`/`..` 段、重复条目）；`ExtractAll` 只能把文件写到目标目录内部，防止 Zip-Slip 类越界。
- 损坏/截断/错误 magic/版本不符 → `BuildPackageFailed=8003`，不会崩溃。
- API：`Write`、`WriteFromDirectory`、`ReadIndex`、`ReadFile`、`ExtractAll`、`IsValidEntryPath`。

## 4. 一键导出流程（`BuildPipeline::Export`）

1. 校验/规范化 `.gebuild`（失败 `BuildConfigInvalid=8001`）。
2. 校验起始场景位于工程根内且存在（失败 `BuildStageFailed=8002`）。
3. 定位 `GERuntime(.exe)`（当前可执行文件同目录，或 `<EngineRoot>/build_agent/bin`、`build/bin`）。
4. 收集工程文件：`project.geproj`（不存在时合成 manifest）+ `assets/**` 全部文件 + 起始场景；
   全部以**工程相对路径**写入归档（路径重映射的基础）。
5. 创建输出目录，复制 `GERuntime` 为 `<executable_name>(.exe)`；MinGW 构建下同时复制运行时 DLL。
6. 写入 `<executable_name>.gepak`。
7. `verify_run=true` 时执行日志校验：通过 `platform::RunProcessHidden` 隐藏启动导出 exe
   参数 `--headless --smoke`（`CREATE_NO_WINDOW` + 空闲优先级 + Job Object 限额），要求：
   - 退出码为 0；
   - 捕获日志中包含 `SMOKE PASS` 与 `Loaded scene '...'`。
   失败 → `BuildPackageFailed=8003`。
8. 无论成功失败都写构建日志 `logs/build_<executable_name>.log`（阶段列表 + `RESULT: OK/FAILED`）。

`BuildResult` 包含：`ok/error/message/outputDir/executablePath/pakPath/logPath/fileCount/pakBytes/
runtimeVerified/runtimeExitCode/runtimeOutput/runtimeDlls/stages`，可用 `ToJson()` 输出 JSON 摘要。

### 命令行导出

```powershell
GEEditor.exe --headless --export <name|file.gebuild> --project <projectDir>
```

- `<file.gebuild>`：读取指定配置；`<name>`：依次查找 `<project>/<name>.gebuild`、
  `<project>/build/<name>.gebuild`，找不到则用工程默认配置（游戏名取 `<name>`）。
- 不创建窗口（`--export` 属于无头模式），stdout 打印 JSON 摘要，成功退出码 0 / 失败 1。

### 编辑器导出（向导 2.0，阶段19）

菜单 **项目 → 导出游戏…** 打开导出向导窗口：
- 目标平台卡片：Windows x64（可用）、Web / Android（灰显预留）；
- 工程与输出：游戏名、起始场景下拉（`BuildPipeline::ListProjectScenes` 扫描 `assets/**/*.gescene`）、可执行文件名（空/未手改时随游戏名自动清洗，并预览将生成的 `<exe>.exe + <exe>.gepak`）、输出目录 + 原生文件夹选择（`platform::PickFolder`）；
- 选项：导出后无头运行校验（默认开）、成功后保存为 `<project>/project.gebuild`（默认开，下次打开自动回填）；
- 点击「一键导出」后：成功卡片显示打包文件数、`.gepak` 大小、运行验证状态（通过/失败/未执行）、输出目录、可执行文件与日志路径，并提供「打开输出文件夹」（`platform::RevealInFileManager`）、「复制输出目录」、「定位构建日志」；失败卡片显示错误与日志并提供重试。
- `BuildPipeline::DefaultConfigForProject` 在工程无 `project.geproj` 或默认起始场景不存在时回退到工程首个 `.gescene`，避免示例工程无法默认导出。

## 5. 独立运行时（`GERuntime`）与路径重映射

启动顺序（`src/runtime/main_runtime.cpp`）：

1. 解析命令行（支持 `--headless` `--smoke` `--frames` `--project` `--scene` `--pak <file.gepak>` 等）。
2. 定位包：显式 `--pak`，否则查找导出 exe 同目录的 `<exeStem>.gepak`，再否则同目录任意 `*.gepak`。
3. 若有包：解压到 `<exeDir>/.gepak_cache/<pakStem>/`（先清理旧缓存；若 exe 目录只读则回退到
   `<BuildTmpDir>/gepak_cache/<pakStem>/`），随后把 `effective.projectDir` 设为解压目录。
   **路径重映射**：`Application::Initialize` 用该目录初始化 `paths::ProjectRoot()`，于是：
   - `SceneModule` 从 `<ProjectRoot>/project.geproj` 读取 `start_scene` 并加载场景；
   - `ResourceManager` 以 `<ProjectRoot>` 为资源基准目录；
   - `LuaVM` 以 `<ProjectRoot>` 解析 `.gelua` 脚本路径；
   所有工程相对路径在导出前后行为一致。
4. 若无包但 exe 同目录存在 `project.geproj`，则把 exe 目录作为工程根（松散资源模式）。
5. 仅注册 `SceneModule`、`ScriptModule`、`BlueprintModule`，无编辑器/ImGui/AI；日志打印
   `GERuntime ready (projectRoot='...', pak='...')` 便于日志校验。
6. 无头 `--smoke` 运行 60 帧后打印 `SMOKE PASS` 并退出 0。

日志：沿用核心日志（`logs/agent_<pid>.log` 或 `logs/ge_<pid>.log`，取决于 headless/agent 模式）。

## 6. 测试覆盖（`tests/unit/TestBuild.cpp`）

- `packaging.gebuild_config_roundtrip_and_validation`
- `packaging.pak_archive_roundtrip_extract_and_safety`
- `packaging.export_pipeline_produces_standalone_exe_and_verified_smoke`（真实模板工程一键导出，
  校验 exe/pak/日志/smoke 输出/运行时 DLL/包内文件/失败分支/相对输出目录与 `.gebuild` 驱动）
- `packaging.cli_export_mode_runs_headlessly`（隐藏子进程 `GEEditor --export` JSON 摘要与产物）
- `packaging.list_project_scenes_for_export_wizard`（场景扫描与默认导出配置回退）

## 7. 限制

- 归档为未压缩格式（MVP 简单可靠）；`.gepak` 启动时解压到本地缓存，后续可替换为内存 VFS。
- 导出未做资源依赖裁剪（打包整个 `assets/` 与 `project.geproj`）。
- 导出产物为当前构建配置下的 `GERuntime` 副本；发布时请使用非 `GE_AGENT_MODE` 的 Release 构建。
