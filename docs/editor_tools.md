# 编辑器工具与平台抽象（阶段16.1）

本文件覆盖 v2.1 增补 16.1：国际化、资源导入向导、只读更新检查、首次启动新手引导与 Linux 平台抽象预留。

## 1. 国际化（i18n）

- 语言文件：`assets/i18n/zh-CN.json`（默认）、`assets/i18n/en-US.json`。
- 编辑器所有新增可见文案使用 `tr("key")`；缺失 key 回退 key 文本并 Warn（`I18n::Get()`）。
- 语言切换：菜单 **编辑器 → 语言 (Language)** → `简体中文 (zh-CN)` / `English (en-US)`；
  选择后立即调用 `I18n::Get().SetLanguage()` 并把 `"language"` 写入 `<ProjectRoot>/user_settings.json`，
  下次启动由 `EditorShell::OnInitialize` 读取该字段初始化语言。
- 测试 `packaging.i18n_languages_and_platform_isolation` 校验 zh-CN 与 en-US 的 key 集合完全一致、
  值非空，并验证运行时切换后 `tr("panel.ai")` 文案变化。

## 2. 资源导入向导（`.geimport`）

- 后端：`src/build/AssetImport.h/.cpp`（`AssetImport::Inspect(path, projectRoot)`）。
- 支持类型：
  - 贴图 `.png/.jpg/.jpeg/.bmp/.tga`（stb_image 头信息）
  - 模型 `.obj`（tinyobjloader）
  - 音频 `.wav/.ogg`（miniaudio 解码）
  - 其他扩展名 → `Error unsupported_format`
- 问题分级（`ImportSeverity`）：
  - **Error**：无法导入（文件缺失 `file_missing`、空文件 `file_empty`、解码失败
    `decode_failed`/`audio_decode_failed`、OBJ 无几何 `obj_no_geometry`/`obj_empty`、音频空
    `audio_empty`、不支持格式）；出现 Error 时 `report.ok=false`，不能生成 `.geimport`。
  - **Warn**：可继续但建议处理（贴图 >4096 px `large_texture`、贴图 >4MB `large_file`、
    OBJ 包围盒 <0.01 `too_small` 或 >1000 `too_large`、音频采样率非 44.1k/48k
    `unusual_sample_rate`、声道 >2 `too_many_channels`）。
  - **Tip**：建议（贴图非 2 次幂 `non_power_of_two` 并给出建议尺寸、RGBA `alpha_channel`、
    OBJ 缺法线 `missing_normals`/缺 UV `missing_uvs`/轴向确认 `axis_check`、音频 >60s
    `long_audio`/<50ms `short_audio`）。
- 输出设置：`AssetImport::SaveSettings(report)` 写入 `<asset 绝对路径>.geimport`：

```json
{
  "format_version": 1,
  "asset": "assets/player.png",
  "type": "texture",
  "ok": true,
  "settings": { "wrap": "clamp", "filter": "linear", "mipmaps": true },
  "stats": { "width": 100, "height": 50, "channels": 4, "file_bytes": 312 },
  "issues": [
    { "severity": "tip", "code": "non_power_of_two", "message": "...", "suggestion": "..." }
  ]
}
```

- 编辑器 UI：菜单 **文件 → 导入资源…** 打开“资源导入向导”窗口（`DrawImportWizard`）：
  输入或由选中资源带入路径 →「校验」显示 Error/Warn/Tip 计数与逐条消息/建议 → 无 Error 时可点
  「生成 .geimport」保存设置；结果通过 `AssetImport::LoadSettings` 可读回。

## 3. 更新检查（只读，失败静默）

- 后端：`src/build/UpdateChecker.h/.cpp`。
- 配置：`<ProjectRoot>/user_settings.json` 中的 `"update_url"`（默认空 = 关闭，不发任何网络请求；
  `UpdateChecker::LoadUrlFromSettings/SaveUrlToSettings` 会保留文件内其它键如 `shortcuts`/`language`）。
- 版本清单 JSON：`{"version":"x.y.z","url":"...","notes":"..."}`（兼容 `latest_version`/`download_url`）。
- `CheckForUpdates(url, currentVersion)` 通过 `platform::HttpSend` 只读 GET（连接 3s / 总超时默认 8s），
  比较语义化版本号（忽略前导 `v` 与 `-`/`+` 后缀），返回状态：
  `Disabled` / `UpToDate` / `UpdateAvailable` / `Failed`。
- **绝不自动下载或安装**；任何网络/HTTP/JSON 失败只写 `Warn` 日志（模块 `updater`，错误码 7002），
  UI 不弹窗、不提示错误（静默），不会阻挡编辑器。
- 菜单 **帮助 → 检查更新**（`RunUpdateCheckAction`）：成功时把结果写入状态栏（发现新版本 / 已是最新 /
  未配置），失败时状态栏保持不变。

## 4. 首次启动 5 步新手引导

- 状态管理：`src/editor/onboarding/Onboarding.h/.cpp`（单例 `Onboarding::Get()`，可无头测试）。
- 状态存于 `user_settings.json` 的 `"onboarding": {"step": n, "completed": bool, "skipped": bool}`；
  保存时合并已有 JSON，不覆盖 `shortcuts` / `language` / `update_url`。
- 5 步内容（i18n key `guide.stepN.title/body`）：
  1. 新建工程（文件→新建 Ctrl+N，选择模板）
  2. 拖节点（场景树/2D 视口 Q/W/E/R，检查器实时更新）
  3. 写一行 Lua（脚本工作区 Ctrl+5，`ge.log("hello")`，Ctrl+S 语法检查与热重载）
  4. 连一个蓝图（蓝图工作区 Ctrl+4，flow.start → debug.print，运行预览）
  5. 运行游戏（▶ / F5，F7 暂停，F6 停止；也可用 AI 助手面板）
- 流程：
  - 首次启动：`EditorShell::OnInitialize` 读取设置，`ShouldShowOnFirstRun()` 为真时自动打开引导窗口。
  - 窗口按钮：跳过（`Skip`）、上一步、下一步、完成（最后一步 `Complete`），每次操作持久化。
  - 帮助 → 新手引导：`ResetForReplay()` 回到第 1 步并重新显示，可反复重看。
  - 有效状态下 `ShouldShowOnFirstRun()` 为 false（已跳过或已完成均不再自动弹出）。

## 5. Linux 平台抽象预留

- 原则：Windows 专属 API 只允许出现在 `src/platform/`（以及构建脚本）；
  `src/` 其它目录不得 `#include <windows.h>` / `<winhttp.h>` / `<psapi.h>`，不得直接使用
  `WinHttp*` / `MiniDumpWriteDump` / Job Object / `CreateProcess` 等符号。
- 平台层文件：
  - `platform/CrashHandlerWin.cpp` / `CrashHandlerPosix.cpp`（minidump / 预留 stub）
  - `platform/HttpClientWin.cpp`（WinHTTP）/ `HttpClientPosix.cpp`（预留 stub）
  - `platform/ProcessWin.cpp`（当前进程 id、峰值内存 psapi、隐藏子进程 Job Object）/
    `ProcessPosix.cpp`（`getpid`/`getrusage` 与 `RunProcessHidden` stub）
  - `platform/GLHeaders.h`（Windows 下集中引入 `<windows.h>` + `<GL/gl.h>`，供 `render/GLRenderer.cpp` 使用）
  - `platform/FileSystem.cpp`、`Window.cpp`、`Input.cpp` 等平台实现
- 核心层通过 `core/CommandLine.cpp`（`platform::CurrentProcessId`）、`benchmark/Benchmark.cpp`
  （`platform::PeakMemoryMb`）、`render/GLRenderer.cpp`（`platform/GLHeaders.h`）等调用平台抽象。
- CMake：`ge_options` 在非 Windows 平台定义 `GE_PLATFORM_LINUX=1`；`WIN32` 分支链接
  `opengl32 dbghelp winhttp psapi`，`else()` 分支编译 `CrashHandlerPosix.cpp`、
  `HttpClientPosix.cpp`、`ProcessPosix.cpp`；配置阶段输出 `[ge_platform] ...` 状态信息。
  Linux 仅为预留分支：SDL2 等依赖可跨平台，但本阶段不承诺 Linux 构建/运行。
- 测试 `packaging.i18n_languages_and_platform_isolation` 扫描 `src/`（排除 `src/platform/`）
  确保无 Windows 头文件/API 泄漏，并校验 CMake 中存在 `GE_PLATFORM_LINUX=1`、
  `GERuntime` 与三个 POSIX 源文件分支。

## 6. 测试覆盖（`tests/unit/TestBuild.cpp`）

- `packaging.asset_import_wizard_grades_issues_and_writes_geimport`
- `packaging.update_checker_readonly_and_silent_failure`
- `packaging.onboarding_guide_state_and_settings_merge`
- `packaging.i18n_languages_and_platform_isolation`
