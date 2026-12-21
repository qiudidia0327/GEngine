# GEngine-CLI 命令行工具

`GEngine-CLI.exe` 是 GEngine 4.1 的统一命令行入口，面向 CI、IDE 插件与自动化脚本：
工程模板初始化、无头测试、打包导出、Lua 脚本执行、资源导入、MCP 服务管理与 profiler trace 聚合。

- 可执行文件：`build_agent/bin/GEngine-CLI.exe`（与 `GEEditor.exe` / `GERuntime.exe` 同目录）
- **安装版可选组件**：在安装向导组件页勾选「命令行工具 gengine」后，会安装 `GEngine-CLI.exe` 与全局包装命令 `gengine`（`%安装目录%\bin\gengine.cmd`），并把 `<安装目录>\bin` 写入当前用户 PATH；之后在**新打开的终端**中可直接运行 `gengine --version` / `gengine doctor` / `gengine test`（等价于 `GEngine-CLI.exe`）。取消勾选则不安装 CLI，安装目录不会出现 `GEngine-CLI.exe` 与 `gengine.cmd`；卸载时自动从用户 PATH 移除。
- 源码：`src/cli/`（`main.cpp` + `CliCore.*` + `CliProcess.*`）
- 单元测试：`tests/unit/TestCli.cpp`（suite=`cli`，编入 GEEditor）
- 构建片段：`cmake/modules/module_cli.cmake`

## 通用约定

```
GEngine-CLI <命令> [选项] [--json]
```

- 所有命令均支持 `--json`：输出机器可读 JSON（错误信息同样进入 JSON 或 stderr）。
- `--help` / `-h`：总帮助；`GEngine-CLI help <command>` 查看子命令帮助。
- `--version`：打印 CLI 与引擎版本。
- `--repl` / `-i`：强制进入交互模式（见下节）。
- 无参数运行：在脚本/已有终端中等价于 `help`；若进程独占一个新控制台（在资源管理器双击、开始菜单「GEngine 命令行 (CLI)」快捷方式），打印帮助后进入 `GEngine>` 交互模式，不会一闪而过。
- **定位说明**：`GEngine-CLI` 是 GEngine 的通用命令行工具（工程/构建/测试/Lua/导入/导出/性能诊断），**没有图形界面，也不是 AI 客户端**；`mcp ...` 只是其中可选的子命令组，用于管理 AI 侧 MCP 服务（状态/安装/启动/停止/列出客户端），其余命令与 AI 无关。

### 交互模式（双击打开或 `--repl`）

```
GEngine> help
GEngine> version
GEngine> template list
GEngine> test cli
GEngine> import "D:\assets\hero.png" --project D:\engine-poject\projects\MyGame
GEngine> exit
```

- 提示符 `GEngine>`，逐行输入命令（等价于在终端里带参数运行 `GEngine-CLI <命令>`），支持用英文双引号包裹含空格的参数。
- 内置 `cls`/`clear` 清屏、`cd <目录>` 切换当前目录、`exit`/`quit`/`q` 退出；空行忽略；`Ctrl+Z` 回车（EOF）也能退出。
- 实现：`src/cli/main.cpp` 通过 `GetConsoleProcessList` 判断是否独占控制台（双击场景），脚本与非交互管道不受影响。
- 错误信息为中文并输出到 stderr；**退出码非 0**：
  - `0` 成功；
  - `1` 通用失败（参数错误、子进程失败、doctor 存在 FAIL、测试失败等）；
  - 透传类命令（`run` / `test` / `export` / `lua` / `mcp`）在子进程异常退出时返回子进程退出码。
- 输出统一 UTF-8（程序启动时设置控制台代码页 65001）。
- 仓库根定位优先级：环境变量 `GE_ENGINE_ROOT` > 从 exe 所在目录逐级向上查找
  （`build_agent/bin/GEngine-CLI.exe` → 上两级为仓库根；安装版 `<install>/bin` → 上一级）
  > 当前工作目录。查找标记：`templates/` 目录且存在 `CMakeLists.txt` 或 `tools/mcp/ge_mcp.py`。

## 命令一览

| 命令 | 作用 |
| --- | --- |
| `version` | 引擎/CLI 版本、构建类型、编译器、平台 |
| `help [command]` | 帮助 |
| `doctor` | 环境与构建健康检查（[OK]/[WARN]/[FAIL]） |
| `init <dir>` | 从模板创建工程 |
| `template list` / `template new <name> <dir>` | 模板列表 / 模板新建 |
| `run` | 启动 GERuntime（`--editor` 用 GEEditor） |
| `test [filter]` | 无头运行单元测试 |
| `export` | 无头打包导出 |
| `lua <script.lua>` | 无头执行 Lua 脚本 |
| `import <file>` | 资源导入（正式 Import / legacy 降级） |
| `mcp status/install/start/stop/list-clients` | MCP 服务与客户端配置 |
| `trace` | 聚合 Chrome Trace profiler 文件 |

---

## version

```bash
GEngine-CLI version
GEngine-CLI version --json
```

人类可读输出示例：

```
GEngine-CLI 4.1.0
引擎名称: GEngine
引擎版本: 4.1.0
构建类型: Debug
编译器: GCC 13.2.0
平台: Windows
```

JSON 字段：`cliVersion`、`engineName`、`engineVersion`、`buildType`、`compiler`、`platform`。
引擎版本取自 `src/core/Version.h` 的 `ge::kEngineName` / `ge::kEngineVersion`，不硬编码。

---

## doctor

逐项检查并输出 `[OK]` / `[WARN]` / `[FAIL]`：

1. 引擎可执行文件（`GEEditor.exe` / `GERuntime.exe`，同目录或上级 `bin`）；
2. 引擎版本；
3. 仓库根定位；
4. `templates/` 模板目录；
5. `projects/` 工程目录；
6. Python 与 `tools/mcp/ge_mcp.py`（`python --version`）；
7. MCP HTTP 健康（8765 端口监听时 GET `/health`）；
8. `logs/` 目录可写（写入探针文件后删除）；
9. `assets/i18n/` 多语言资源。

存在任意 `FAIL` 时退出码为 1（`WARN` 不影响退出码）。

```bash
GEngine-CLI doctor
GEngine-CLI doctor --json
```

JSON 结构：`root`、`exeDir`、`summary{ok,warn,fail}`、`checks[{name,status,detail}]`。

---

## init

```bash
GEngine-CLI init <dir> [--template blank] [--force] [--json]
```

- 从 `<repo>/templates/<name>` 递归复制到 `<dir>`（相对路径基于当前工作目录解析）。
- 默认模板 `blank`；模板不存在时列出全部可用模板并退出 1。
- 目标目录已存在且非空、未指定 `--force` 时拒绝覆盖；`--force` 采用合并覆盖（不删除目标中模板之外的文件）。
- 复制后校验 `<dir>/project.geproj` 存在，否则报错。

```bash
GEngine-CLI init build_agent/_cli_tmp/NewProj --template blank
GEngine-CLI init D:\games\MyGame --template 2d_platformer --force --json
```

JSON：`{ok, target, template, projectFile}`。

---

## template

```bash
GEngine-CLI template list [--json]
GEngine-CLI template new <name> <dir> [--force] [--json]
```

`template list` 读取每个模板 `project.geproj` 的 `name` / `description` 展示；
`template new <name> <dir>` 等价于 `init <dir> --template <name>`。

内置模板：`blank`、`2d_platformer`、`fps_target`、`neon_breaker`、`zombie_rogue`。

---

## run

```bash
GEngine-CLI run [--project <dir>] [--scene <file>] [--renderer auto|opengl|vulkan]
                [--frames N] [--headless] [--editor] [--] <额外参数...>
```

- 默认启动 `GERuntime.exe`；`--editor` 启动 `GEEditor.exe`。
- 自动在 exe 同目录、上级 `bin`、`build_agent/bin`、`build/bin`、`dist` 中查找引擎可执行文件。
- `--headless` 时自动追加 `--headless --no-agent`（避免 agent 隔离模式默认开启）。
- `--renderer` 透传 `auto|opengl|vulkan`；`--frames N` 透传 `--frames N`。
- `--` 之后的参数原样透传给引擎（例如 `-- --pak game.gepak`）。
- 子进程输出实时逐行回显，退出码原样透传。

```bash
GEngine-CLI run --project projects/MyGame --scene assets/scenes/main.gescene
GEngine-CLI run --project projects/MyGame --headless --frames 120 --renderer opengl
GEngine-CLI run --editor --project projects/MyGame
```

`--json` 模式：`{ok, exitCode, exe, args, output, launchError}`。

---

## test

```bash
GEngine-CLI test [filter] [--timeout N] [--benchmark] [--json]
```

- 普通模式：`GEEditor.exe --headless --run-tests [filter] --no-agent [--test-timeout N]`。
  `filter` 为测试名子串（如 `cli.`、`animation.`）；省略则运行全部测试。
- `--benchmark`：改为 `GEEditor.exe --headless --benchmark --no-agent`。
- 实时回显引擎输出，并解析 `[SUMMARY] total=.. passed=.. failed=..`；
  末尾打印 `GEngine-CLI 测试摘要`。子进程退出码非 0 或 `failed>0` 时返回 1。

```bash
GEngine-CLI test cli.
GEngine-CLI test animation. --timeout 60
GEngine-CLI test --benchmark
GEngine-CLI test cli. --json
```

JSON：`{ok, exitCode, total, passed, failed, output, launchError}`。

> 说明：测试框架的 `[SUMMARY]` 行格式为
> `[SUMMARY] total=%d passed=%d failed=%d time=%lld ms`。

---

## export

```bash
GEngine-CLI export [--project <dir>] [--out <name|file.gebuild>] [--json]
```

包装引擎无头打包：

```
GEEditor.exe --headless [--project <dir>] --export <out> --no-agent
```

- `--out` 对应引擎 `--export <name|file.gebuild>`：可以是构建配置名称或 `.gebuild` 配置文件路径；
  省略时使用默认名称 `export`。
- 引擎导出成功后会自行执行隐藏的 `--headless --smoke` 校验并打印 JSON 摘要；CLI 透传输出与退出码。

```bash
GEngine-CLI export --project projects/MyGame --out MyGame
GEngine-CLI export --project projects/MyGame --out build/MyGame.gebuild
```

---

## lua

```bash
GEngine-CLI lua <script.lua> [--project <dir>] [--frames N] [--with-scene] [--headless] [--json]
```

调用 `GEEditor.exe --run-lua <script> [--project <dir>] [--with-scene] [--lua-frames N] [--headless] --no-agent`
无头执行 Lua 脚本（GERuntime 不支持 `--run-lua`，故统一走 GEEditor）。

- `--with-scene`：执行脚本前预热并加载工程场景；
- `--frames N`：脚本执行后步进 N 帧确定性场景帧（透传 `--lua-frames`）。

```bash
GEngine-CLI lua tools/hello.lua
GEngine-CLI lua scripts/check.lua --project projects/MyGame --with-scene --frames 30
```

---

## import

```bash
GEngine-CLI import <file> [--project <dir>] [--dest <subdir>] [--slice WxH] [--json]
```

资源导入，优先调用 `ge::AssetImport::Import(source, projectRoot, options)`：

- `--dest <subdir>`：`assets/` 下的相对子目录（如 `textures/ui`），写入 `options.dest`；
- `--slice WxH`：图集切片尺寸，转换为 `options.slice = {tileWidth, tileHeight}`
  （也支持 `WxHxM xS` 形式，附带 margin/spacing）；
- 输出 `importedTo`、`issues`（severity/code/message/suggestion）与 `stats`。

在 `AssetImport::Import` 尚未落地的构建中，CLI 通过 SFINAE 自动降级：
调用 `AssetImport::Inspect` 校验后，按类型复制到 `assets/textures|models|sounds|imports/`，
输出标注 `(legacy copy)`；Import 落地后无需改 CLI 代码即自动切换。

```bash
GEngine-CLI import assets/player.png --project projects/MyGame
GEngine-CLI import assets/atlas.png --dest textures/ui --slice 128x128 --json
```

JSON：`{ok, legacyCopy, importedTo, type, issues[], stats{}}`。

---

## mcp

```bash
GEngine-CLI mcp status [--json]
GEngine-CLI mcp install [--client <name>] [--dry-run]
GEngine-CLI mcp start [--port N] [--restart]
GEngine-CLI mcp stop
GEngine-CLI mcp list-clients
```

- `status`：`python tools/mcp/ge_mcp.py --status [--json]`，输出透传。
- `install`：`powershell -NoProfile -ExecutionPolicy Bypass -File scripts/install_mcp.ps1 -Client <name> -ProjectRoot <root> [-DryRun]`。
  客户端名支持 `auto|doubao|claude|cursor|windsurf|qoder|trae|workbuddy|vscode|claude-code|all`
  （以安装脚本实际支持为准）。
- `start`：`scripts/start_mcp_http.ps1 [-Port N] [-Restart]`（默认端口 8765）。
- `stop`：`scripts/start_mcp_http.ps1 -Stop`。
- `list-clients`：`scripts/install_mcp.ps1 -ListClients`。

脚本缺失或当前版本尚未支持对应参数时，CLI 给出清晰中文错误（例如安装脚本升级未完成时
`-Client/-DryRun/-ListClients` 会被预检拦截并提示等待升级）。

```bash
GEngine-CLI mcp status
GEngine-CLI mcp install --client doubao --dry-run
GEngine-CLI mcp start --port 8765
GEngine-CLI mcp stop
```

---

## trace

```bash
GEngine-CLI trace [--file <path>] [--top N] [--threads] [--json]
```

读取 Chrome Trace JSON（默认 `<repo>/logs/profiler_trace.json`，或 `--file` 指定；
也可用环境变量 `GE_PROFILE_TRACE` 指定），聚合 `traceEvents`：

- 总事件数、时间跨度（`ts`/`dur`，微秒）；
- 线程列表（`--threads`，含 `thread_name` 元数据）；
- Top N 热点：按 `name + file:line` 聚合 `dur` 总和、次数、最大值，按总耗时降序。

人类可读输出示例：

```
Trace: D:/engine-poject/logs/profiler_trace.json
事件数: 1284  时间跨度: 42.318 ms  线程: 3
Top 5 热点（按总耗时）:
  #  总耗时(ms)   次数   最大(ms)   名称  文件:行号
  1       12.345     100       0.123  Update  src/scene/Scene.cpp:128
```

`--json` 输出 `{file, eventCount, spanUs, spanMs, threads[], top[]}`。
文件不存在时提示先运行 `GEEditor.exe --headless --benchmark` 生成 trace。

---

## 退出码

| 退出码 | 含义 |
| --- | --- |
| 0 | 成功 |
| 1 | 参数/环境错误、doctor 有 FAIL、测试失败、导入失败、子进程启动失败 |
| 其他 | `run`/`test`/`export`/`lua`/`mcp` 透传的引擎子进程退出码 |

---

## IDE / CI 集成

### CI 无头测试

```powershell
# Windows PowerShell
GEngine-CLI.exe test cli. --json
if ($LASTEXITCODE -ne 0) { exit 1 }
```

```bash
# 任意 shell（输出 JSON 便于解析）
./build_agent/bin/GEngine-CLI test --json | jq '.failed'
```

### 新建工程并运行冒烟

```powershell
GEngine-CLI.exe init build_agent/_ci_tmp/Game --template blank --json
GEngine-CLI.exe run --project build_agent/_ci_tmp/Game --headless --frames 60
```

### 环境预检

```powershell
GEngine-CLI.exe doctor --json | ConvertFrom-Json | Select-Object -ExpandProperty summary
```

### 打包导出

```powershell
GEngine-CLI.exe export --project projects/MyGame --out MyGame --json
```

### 注意事项

- CLI 不执行 `git` 操作；仓库根通过 exe 路径与 `GE_ENGINE_ROOT` 定位，可在 CI 中显式设置
  `GE_ENGINE_ROOT` 指向检出目录。
- `run`（非 `--headless`）会启动带窗口的引擎进程，CI 中请始终使用 `--headless`。
- `mcp start` 由 `start_mcp_http.ps1` 后台启动 pythonw 服务；`mcp stop` 按端口停止。
- 所有子进程均以 `CREATE_NO_WINDOW` 方式运行（`run` 非 headless 除外，由引擎自身创建窗口），
  不会弹出控制台窗口。
