# Windows 安装包（GEngine Setup）

面向最终用户的 GEngine 4.2.0 Windows 安装向导，由 Inno Setup 6.7.4 生成，单文件 exe，中文界面。

## 产物与构建

- 产物：`dist\GEngine-Setup-4.2.0.exe`
- 构建脚本：`scripts\build_installer.ps1`
- Inno 脚本：`installer\GEngine.iss`
- 中文语言文件：`installer\ChineseSimplified.isl`（Inno Setup 官方仓库 Unofficial，6.5.0+）
- 许可与说明：`installer\LICENSE.txt`（MIT + 第三方组件 + 安装说明，同时作为安装向导许可页）
- 图标：`assets\branding\ge-icon.ico`

可重复构建（任意目录执行）：

```powershell
# 使用 build_agent\bin 里的 GEEditor.exe / GERuntime.exe 重新打包
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1

# 可选参数
#   -Version 4.2.0          覆盖版本号（默认 4.2.0）
#   -BuildDir build_agent   二进制所在构建目录（读 <BuildDir>\bin）
#   -DistDir dist           安装包输出目录
#   -NoStrip                不剥离调试符号（安装包会明显变大）
#   -SkipPythonEmbedded     不捆绑 Python 3.12 Embedded（组件 python 无文件）
#   -ForceDownload          强制重新下载 Inno Setup / .isl / Python Embedded
```

脚本行为：

1. 自动定位 Inno Setup：优先使用仓库内缓存的 `.tools\innosetup\app\ISCC.exe`；找不到时下载官方 `innosetup-6.7.4.exe`（GitHub release）并静默安装到 `.tools\innosetup\app`（当前用户，无需管理员权限）。
2. 首次构建会自动下载 `installer\ChineseSimplified.isl` 与 `.tools\python-embed\python-3.12.10-embed-amd64.zip`，之后离线复用。
3. 暂存到 `build_agent\installer\stage\`，并写出文件清单 `build_agent\installer\stage-manifest.txt` 和构建摘要 `build_agent\installer\build-summary.json`。
4. **只在暂存目录中**对副本执行 `strip --strip-all`（`.toolchain\mingw64\bin\strip.exe`），绝不修改 `build_agent\bin` 原文件。典型体积：
   - `GEEditor.exe`：225.4 MB（Debug，未剥离）→ 17.7 MB
   - `GERuntime.exe`：99.5 MB（Debug，未剥离）→ 10.4 MB
   - 最终安装包：约 16 MB（LZMA2/max 压缩）
5. 调用 `ISCC.exe` 编译，输出 `dist\GEngine-Setup-<version>.exe` 并打印 SHA-256。

### 打包范围与排除项

只打包发布所需内容（暂存树约 55.1 MB / 123 个文件）：

| 暂存目录/文件 | 说明 |
|---|---|
| `bin\` | `GEEditor.exe`、`GERuntime.exe`、`libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll`；可选组件 `cli` 额外安装 `GEngine-CLI.exe` 与 `gengine.cmd` |
| `assets\` | 内置资源：i18n、shaders、branding、materials、models、scenes、scripts、blueprints |
| `templates\` | 5 个项目模板：`blank`、`2d_platformer`、`fps_target`、`neon_breaker`、`zombie_rogue` |
| `docs\` | 顶层文档 `.md` / `.json`（16 个文件） |
| `tools\mcp\` | `ge_mcp.py`、`mcp.json.example`、`README.md` |
| `scripts\` | `install_mcp.ps1`、`start_mcp_http.ps1`、`notify_env_change.ps1`（CLI PATH 变更广播） |
| `python\`（可选组件） | 官方 Python 3.12.10 Embedded（amd64，解压后约 25 MB，压缩后约 11 MB 级增量） |
| 根目录文件 | `安装MCP.bat`、`启动MCP服务.bat`、`停止MCP服务.bat`、`README.md`、`CHANGELOG.md`、`LICENSE.txt`、`THIRD_PARTY_NOTICES.md`、`CMakeLists.txt` |

特意排除：`build_agent`（日志、中间产物、测试临时目录）、`.toolchain`（约 1.35 GB）、`.tools`、`tests`、`.git`、`projects`、`logs`、根目录开发用 `StartEditor.cmd` / `Play*.cmd`（写死 `build_agent\bin`）、`docs\showcase`（24 张截图约 9.2 MB）。`CMakeLists.txt` 虽是构建文件，但 `ge::paths::EngineRoot()` 依靠 `CMakeLists.txt` + `assets\` 识别引擎根，必须随包提供；安装后可执行文件位于 `{app}\bin\`，编辑器向上查找到 `{app}` 并正确解析 `assets\`、`templates\`、`docs\`。

## 安装向导

双击 `GEngine-Setup-4.2.0.exe` 进入中文向导：

1. **欢迎页**：GEngine 4.2.0 简介。
2. **许可/说明页**：MIT 许可、第三方组件、安装说明；必须选择「我同意此协议」才能继续。
3. **选择安装目录页**：默认 `%LOCALAPPDATA%\Programs\GEngine`（当前用户安装，不需要管理员权限，不会弹 UAC）。
4. **选择组件页**：
   - `GEngine 编辑器与运行时（必需）`（`core`，固定勾选）
   - `命令行工具 gengine（GEngine-CLI 与全局 gengine 命令，加入用户 PATH）`（`cli`，默认勾选；自定义安装可取消，取消后不安装 CLI 也不改 PATH）
   - `示例模板与文档（templates、docs）`（`examples`）
   - `MCP AI 开发支持（stdio 配置、HTTP 启停脚本、一键安装脚本）`（`mcp`）
   - `捆绑 Python 3.12 Embedded`（`python`，系统没有 Python 时供 MCP 使用）
5. **附加任务页**：
   - 创建开始菜单快捷方式（默认勾选）
   - 创建桌面快捷方式（默认不勾选）
   - 安装时自动配置 stdio MCP（写入 `.mcp.json`，仅当勾选 `mcp` 组件时出现，默认勾选）
   - 在桌面创建“GEngine MCP 一键启动”快捷方式（仅当勾选 `mcp` 组件时出现，默认勾选；目标为 `{app}\启动MCP服务.bat`，图标取 `{app}\bin\GEEditor.exe`，双击等价于双击 `启动MCP服务.bat` 拉起本地 MCP HTTP 服务）
6. **安装进度页**：复制文件，并在 `ssPostInstall` 阶段调用 `scripts\install_mcp.ps1 -PythonExe <python> -SmokeTest -Force` 完成 MCP 配置；若勾选 `cli` 组件，同时将 `<安装目录>\bin` 追加到 HKCU `Environment\Path`（去重、保留 REG_EXPAND_SZ 类型）并广播 `WM_SETTINGCHANGE`。
7. **完成页**：可选「立即启动 GEngine 编辑器」（默认勾选，执行 `bin\GEEditor.exe --no-agent`）与「立即启动 MCP HTTP 服务」（默认不勾选，执行 `scripts\start_mcp_http.ps1`，`http://127.0.0.1:8765/mcp`）。静默安装时这两项不会自动启动。

开始菜单（`GEngine` 组）会创建：GEngine 编辑器、GEngine 命令行 (CLI)（仅在勾选 `cli` 组件时）、用户手册（README）、MCP 一键安装（生成 .mcp.json）、启动 MCP HTTP 服务、停止 MCP HTTP 服务、卸载 GEngine。编辑器快捷方式带 `--no-agent`，因为 `build_agent` 构建启用了 `GE_AGENT_MODE=ON`，不带该参数会进入无头 Agent 模式而不是打开 GUI。

桌面快捷方式（均受组件/任务条件控制）：`GEngine.lnk`（任务 `desktopicon`，默认不勾选，目标 `bin\GEEditor.exe --no-agent`）与 `GEngine MCP 一键启动.lnk`（任务 `desktopmcpicon`，`Components: mcp`，默认勾选，目标 `启动MCP服务.bat`，图标 `bin\GEEditor.exe`）。取消勾选 MCP 组件时，附加任务页不显示 MCP 两个任务（`mcp_stdio`、`desktopmcpicon`），也不会创建桌面 MCP 快捷方式；卸载时由 Inno Setup 自动移除这两个桌面快捷方式。

### 安装后的目录结构

```
<安装目录>\
├─ bin\GEEditor.exe, GERuntime.exe, libgcc_s_seh-1.dll, libstdc++-6.dll, libwinpthread-1.dll
│      GEngine-CLI.exe, gengine.cmd                         （勾选 CLI 组件时）
├─ assets\...
├─ templates\{blank,2d_platformer,fps_target,neon_breaker,zombie_rogue}
├─ docs\...
├─ tools\mcp\ge_mcp.py, mcp.json.example, README.md
├─ scripts\install_mcp.ps1, start_mcp_http.ps1, notify_env_change.ps1
├─ python\python.exe, pythonw.exe, python312.dll, ...    （勾选捆绑 Python 时）
├─ 安装MCP.bat、启动MCP服务.bat、停止MCP服务.bat
├─ README.md、CHANGELOG.md、LICENSE.txt、THIRD_PARTY_NOTICES.md、CMakeLists.txt
├─ .mcp.json                                              （自动配置 MCP 时生成）
├─ unins000.exe、unins000.dat
└─ build_agent\、logs\                                    （运行时/测试生成，卸载时清理）
```

## MCP 一键配置与 Python 选择

### 安装时自动配置（组件 `mcp` + 任务 `mcp_stdio`）

1. 安装脚本按以下顺序查找 Python 3.8+：
   - `%LOCALAPPDATA%\Programs\Python\Python314 / 313 / 312 / 311 / 310 / 39`
   - `C:\Python314 / 313 / 312 / 311 / 310`
   - 注册表 `HKCU` / `HKLM` 的 `Software\Python\PythonCore\<ver>\InstallPath`
   - `PATH` 中的 `python.exe`
   - 最后兜底 `{app}\python\python.exe`（捆绑的 Python 3.12 Embedded）
2. 找到 Python 后调用：
   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File "{app}\scripts\install_mcp.ps1" `
       -PythonExe "<python.exe>" -SmokeTest -Force
   ```
   生成 `{app}\.mcp.json`（只含 `command` + `args`，无写死环境变量），并真实执行 MCP `initialize + tools/list + engine_info` 冒烟，校验 `engine_root` 与 `engine_version=4.2.0`。
3. 若系统没有 Python 且用户取消了捆绑 Python 组件：安装程序弹出中文提示，说明可安装 Python、重装并勾选捆绑 Python，或安装后双击 `安装MCP.bat`；编辑器与模板仍可正常使用。
4. 若 `install_mcp.ps1` 返回非零退出码或 PowerShell 无法启动：弹出中文错误码提示，安装完成后可双击 `安装MCP.bat` 重试。

安装后的 `.mcp.json` 示例（系统已有 Python 时）：

```json
{
  "mcpServers": {
    "ge-engine": {
      "command": "C:\\Users\\<user>\\AppData\\Local\\Programs\\Python\\Python312\\python.exe",
      "args": [
        "C:\\Users\\<user>\\AppData\\Local\\Programs\\GEngine\\tools\\mcp\\ge_mcp.py"
      ]
    }
  }
}
```

使用捆绑 Python 时 `command` 指向 `<安装目录>\python\python.exe`。`ge_mcp.py` 通过 `Path(__file__).resolve().parents[2]` 自定位安装目录，并通过 `bin\GEEditor.exe` / `bin\GERuntime.exe` 自动发现编辑器与运行时，因此 `.mcp.json` 中无需任何 `env`。

### HTTP MCP 服务

- `启动MCP服务.bat`：调用 `scripts\start_mcp_http.ps1`，优先 `GE_PYTHON` 环境变量，其次系统 Python（`%LOCALAPPDATA%\Programs\Python\Python3xx` / `py` / `PATH`），最后兜底 `python\python.exe` 与 `python\pythonw.exe`；隐藏窗口启动 `ge_mcp.py --http 8765`，轮询 `http://127.0.0.1:8765/health`。
- 安装包在勾选 `mcp` 组件且保留默认任务时，会在桌面创建 `GEngine MCP 一键启动.lnk`（TargetPath=`{app}\启动MCP服务.bat`，WorkingDirectory=`{app}`，IconLocation=`{app}\bin\GEEditor.exe,0`）；双击该快捷方式与双击安装目录中的 `启动MCP服务.bat` 等价，控制台会在服务启动后停在“按任意键继续”，可直接关闭窗口（后台 `pythonw` 服务继续运行）。
- `停止MCP服务.bat`：调用同一脚本 `-Stop`，按监听端口结束进程。
- 日志：`<安装目录>\build_agent\mcp_http.log`（首次启动自动创建 `build_agent`）。
- 豆包工作自定义连接器：Transport 选 HTTP，Server URL 填 `http://127.0.0.1:8765/mcp`，请求头留空。

### 引擎搬家

安装目录可整体移动到任意位置。移动后只需在新位置双击 `安装MCP.bat`：

- bat 基于 `%~dp0` 定位自身，调用同目录 `scripts\install_mcp.ps1`；
- 脚本重新生成指向新位置的 `.mcp.json` 并冒烟；
- `启动MCP服务.bat` / `停止MCP服务.bat` 同样自动跟随；
- 已有的 AI 客户端 MCP 配置若仍指向旧路径，更新为新的 `.mcp.json`（或把 `.mcp.json` 复制到 AI 客户端读取的位置）即可。

## 卸载

- 入口：Windows「设置 → 应用 → GEngine 4.2.0」、控制面板「程序和功能」，或开始菜单 `GEngine\卸载 GEngine`。
- 注册表（当前用户安装）：
  - `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6C2E9B7A-4F3D-4E8B-9A51-8E2F0B7C2800}_is1`
  - `HKCU\Software\GEngine`（`InstallPath` / `Version` / `EditorExe`，卸载时删除）
- 卸载会移除：安装的全部文件、开始菜单组与快捷方式、桌面快捷方式、上述注册表项，以及运行期生成的 `.mcp.json`、`build_agent\`、`build\`、`logs\`、`.autosave\`、`user_settings.json`、`editor_layout.ini`。
- 静默卸载：
  ```powershell
  "<安装目录>\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART
  ```

## 实测验证（2026-12-22，v4.2.0）

1. 构建：`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1 -Version 4.2.0`
   - 输出 `dist\GEngine-Setup-4.2.0.exe`，大小 **18,100,084 字节（17.26 MB）**；Inno Setup 6.7.4，LZMA2/max。
   - SHA-256：`433DF84B217DF3813AFEB14DDEFB4B75D6EBD07E7532C37FA5CF6E942A09E01E`。
2. 静默安装（当前用户）：
   ```powershell
   GEngine-Setup-4.2.0.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART `
       /COMPONENTS=core,cli,examples,mcp,python /TASKS=mcp_stdio
   ```
   - 退出码 0；`HKCU` 卸载项显示 `GEngine 4.2.0` / `4.2.0`。
   - 根目录安装 4 个 MCP 脚本：`安装MCP.bat`、`启动MCP服务.bat`、`停止MCP服务.bat`、`查看MCP状态.bat`（4.2.0 新增补装）。
3. **可选 CLI 组件实测**：
   - 勾选 CLI 安装后 `bin\GEngine-CLI.exe`、`bin\gengine.cmd` 存在；`GEngine-CLI.exe --version` 输出 `GEngine-CLI 4.2.0` 与 `引擎版本: 4.2.0`。
   - `GEEditor.exe --version` / `GERuntime.exe --version` 均输出 `GEngine v4.2.0 - 游戏引擎，难点消失`。
4. **MCP 实测**：
   - 安装目录 `.mcp.json` 指向本机 Python 3.12 与安装目录 `tools\mcp\ge_mcp.py`；运行安装目录 `scripts\install_mcp.ps1 -Client doubao -DryRun -SmokeTest` 通过，`engine_info` 返回 `engine_root=<安装目录>`、`editor=<安装目录>\bin\GEEditor.exe`、`version=4.2.0`。
   - AI 面板同款启动方式（`RunProcessHidden(..., containInJob=false)` 调用 `start_mcp_http.ps1`）实测：脚本返回后 `pythonw` 服务继续存活，等待 7 秒后 `GET /health` 仍返回 200 且心跳持续刷新；`start_mcp_http.ps1 -Stop` 可正常停止并清理状态文件。
5. 主题切换回归：150% UI 缩放下连续重复应用主题 7 次后，`WindowMinSize`、`WindowPadding`、`WindowBorderHoverPadding` 保持不变；离屏截图确认深色/浅色主题下工具栏与状态栏高度正常、无黑色遮挡层；欢迎页已无「快速进入」入口。

> 历史 4.1.0 的完整安装/卸载/GUI 验证记录保留在 CHANGELOG 4.1.0 条目与 git 历史中。

## 已知限制

- 安装包未做代码签名，首次运行可能触发 Windows SmartScreen「未知发布者」提示，选择「更多信息 → 仍要运行」即可。
- `docs\showcase` 截图与开发用 `Play*.cmd` / `StartEditor.cmd` 不随安装包分发；模板与文档正文完整提供。
- 默认按当前用户安装（`PrivilegesRequired=lowest`），不提供 all-users 模式安装到 `Program Files`。
- 捆绑 Python 为官方 Embedded 发行版（无 pip / ensurepip）；MCP 服务器与安装脚本只用标准库，无需 pip。如需第三方包，请使用系统 Python 并通过 `GE_PYTHON` 指定。
- 安装时 MCP 自动配置优先使用系统 Python；只有系统没有 Python 时才使用捆绑 Python。安装后可用 `安装MCP.bat` 或 `-PythonExe` 切换。
- 完成页的「立即启动 GEEditor」在静默安装（`/VERYSILENT`）下按 `skipifsilent` 跳过，避免自动化验证时残留 GUI 进程。