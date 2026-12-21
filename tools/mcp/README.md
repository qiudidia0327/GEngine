# GEngine MCP 服务器（ge-mcp）

让 Qoder / Trae / WorkBuddy 等 AI 客户端通过标准 MCP（stdio + JSON-RPC 2.0）直接操作 GEngine：打开工程、读写场景节点与组件、执行 Lua、跑单测/UI 冒烟、打包游戏、读取日志。

- **零第三方依赖**：只用 Python 3.8+ 标准库，不需要 `pip install`，不需要 API Key，不需要网络。
- **零额外服务**：默认 stdio 模式不监听端口，由 AI 客户端以子进程方式启动；豆包工作「自定义连接器」用 HTTP 模式时由 `启动MCP服务.bat` 在后台监听 `127.0.0.1:8765`（见第 10 节）。日志只写 stderr（HTTP 模式另写 `build_agent\mcp_http.log`），stdio 下 stdout 只输出 JSON-RPC。
- **零写死路径**：`ge_mcp.py` 根据自身位置 `Path(__file__).resolve().parents[2]` 推导引擎根目录，并自动搜索 `GEEditor.exe` / `GERuntime.exe`；换目录、换盘符、搬到新机器都不用改脚本。
- **粗粒度工具**：AI 一次调用即可完成“建节点 + 加组件 + 改属性 + 回读确认”等常见任务，不需要十几步零散操作。

## 1. 一键安装

### 方式 A：双击（推荐）

在引擎根目录双击：

```text
安装MCP.bat
```

它会弹出菜单：1) 默认 auto（工程 `.mcp.json` + 已检测到的客户端）；2) 全部客户端 all；3) 仅工程 `.mcp.json`；4) 列出客户端；5) 退出。脚本会：

1. 自动找 Python（优先 `%LOCALAPPDATA%\Programs\Python\Python312\python.exe`，也支持 PATH / 其他常见目录）；
2. 调用 `scripts\install_mcp.ps1`（统一 STDIO，args 带 `--project`）；
3. 自动找 `build_agent\bin\GEEditor.exe`（以及同目录的 `GERuntime.exe`）；
4. 按 `-Client` 合并写入对应配置（保留其它 server，UTF-8 无 BOM）；
5. 选择 1/2/3 时用 `initialize + tools/list + engine_info` 做真实冒烟；
6. 失败时停在窗口里显示原因（`pause`），成功也会停留提示。

### 方式 B：命令行（可在任意目录执行）

PowerShell 5.1 示例（路径用 `<>` 替换成你的实际路径）：

```powershell
# 默认 auto
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client auto -SmokeTest
# 列出支持的客户端 / 只预览不写盘
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -ListClients
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client all -DryRun
```

脚本内部只用 `$PSScriptRoot` 推导引擎根，**不依赖当前工作目录**，所以从哪个目录运行都可以。

`-Client` 取值：`auto`（默认）、`doubao`、`qoder`、`trae`、`workbuddy`、`claude-code`（以上写工程根 `.mcp.json`）、`claude`（`%APPDATA%\Claude\claude_desktop_config.json`）、`cursor`（`%USERPROFILE%\.cursor\mcp.json`）、`windsurf`（`%USERPROFILE%\.codeium\windsurf\mcp_config.json`）、`vscode`（工程根 `.vscode\mcp.json`，`servers` 格式）、`all`。

常用参数：

```powershell
# 指定 Python / 编辑器（自动搜索失败时）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" `
  -PythonExe "C:\Users\<你>\AppData\Local\Programs\Python\Python312\python.exe" `
  -EditorExe "<引擎根>\build_agent\bin\GEEditor.exe" -Client auto -SmokeTest

# 给另一个游戏工程写配置（args 里带 --project）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" `
  -ProjectRoot "D:\my-game" -Client doubao -SmokeTest

# 合并进 Claude Desktop
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client claude -SmokeTest
```

> 引擎需要先完成构建（`GEEditor.exe` 存在）。`lua_eval`、`run_tests`、`run_smoke`、`export_game` 依赖编辑器无头模式；纯场景读写不依赖编辑器启动。

## 2. 生成的 `.mcp.json`（可移植）

默认只写 `command` 和 `args`（`args` 含 `--project <工程根>`），**不带 `env`**（`ge_mcp.py` 会自己定位引擎、编辑器与运行时）：

```json
{
  "mcpServers": {
    "ge-engine": {
      "command": "C:\\Users\\<你>\\AppData\\Local\\Programs\\Python\\Python312\\python.exe",
      "args": [
        "<引擎根>\\tools\\mcp\\ge_mcp.py",
        "--project",
        "<工程根>"
      ]
    }
  }
}
```

- `command` 也可以手填成 `"python"`（当 Python 已加入 `PATH` 时）。
- 只有显式传了 `-EditorExe` 时才写入可选的 `env.GE_EDITOR_EXE`；工程根通过 `--project` 参数传递，其余场景不需要 `env`。
- VS Code 使用顶层 `"servers"` 键（安装脚本 `-Client vscode` 自动切换）。
- 如果引擎搬到了新位置：**在新位置重新双击 `安装MCP.bat`（或重跑安装脚本）即可**，然后重启 AI 客户端。

Qoder / Trae / WorkBuddy 的配置方式略有差异，但都使用同一套 stdio 字段：

- **项目级**：把上面的 JSON 放到客户端支持的项目 MCP 配置文件（常见为项目根 `.mcp.json` 或 `mcp.json`），重启客户端并启用 `ge-engine`。
- **全局/手动**：在客户端 MCP 设置中选择“添加 stdio 服务器”，`command` 填 `python` 或 python.exe 绝对路径，`args` 填 `ge_mcp.py` 的绝对路径。
- 可参考 `tools/mcp/mcp.json.example`。

## 3. 自动定位规则与环境变量

`ge_mcp.py` 的默认行为：

| 项 | 默认定位方式 | 可选覆盖（仅在显式设置时生效） |
|---|---|---|
| 引擎根 | `tools/mcp/ge_mcp.py` 向上两级：`Path(__file__).resolve().parents[2]` | — |
| 工程根 | 默认等于引擎根；也可调用 `project_open(path=...)` 切换 | `GE_PROJECT_ROOT` |
| `GEEditor.exe` | 在引擎根 / 工程根下搜索 `build_agent\bin`、`build\bin`、`build\*\Debug|Release`、`dist`、`builds`、`out` 等，再做深度 4 的有限递归搜索，优先最新构建 | `GE_EDITOR_EXE` |
| `GERuntime.exe` | 优先与编辑器同目录 | `GE_RUNTIME_EXE` |
| 命令超时 | `300` 秒（导出默认 `900` 秒） | `GE_MCP_TIMEOUT` |
| 状态/活动日志目录 | `<引擎根>\logs`（`mcp_status\`、`mcp_activity.jsonl`） | `GE_MCP_LOG_DIR` |
| stdio 客户端标签 | `mcp-client`（也可用 `--client`） | `GE_MCP_CLIENT` |

说明：

- `GE_PROJECT_ROOT` / `GE_EDITOR_EXE` / `GE_RUNTIME_EXE` **只有显式设置时才会覆盖默认值**；没设置时完全不依赖客户端的工作目录。
- `ge_mcp.py --project <dir>` 可在启动时切换工程根（安装脚本默认写入）；`--status [--json]` 查询运行状态，`--stop-http` 停止记录在案的 HTTP 服务。
- `engine_info` 会返回 `engine_root`、`project_root`、`root_source`（`script` / `GE_PROJECT_ROOT` / `project_open`）、`editor_exe`、`runtime_exe`、`engine_version` 等字段，可用来确认定位结果。
- 打包目录：`export_game` 会在当前工程下生成 `dist\<工程名>`（或 `output_dir` 指定目录），MCP 的编辑器/运行时搜索也覆盖 `dist`、`builds`、`out` 等目录，方便引擎搬迁后直接使用。

### 运行状态与活动日志（logs/）

- `logs/mcp_status/<pid>.json`：每个运行中的服务一个文件，5 秒心跳，退出时删除。字段：`pid, transport, host, port, client, project_root, started_at, last_heartbeat, call_count, last_call{tool,ok,ts,duration_ms}, version`。HTTP 客户端识别读 `X-MCP-Client` 头 / `?client=`；stdio 读 `--client` / `GE_MCP_CLIENT`。
- `logs/mcp_activity.jsonl`：追加式事件流（`tool_call`/`tool_result`/`error`，AI 类工具额外写 `ai_request`/`ai_response`），超过 5MB 轮转为 `.1`。
- CLI：`python tools/mcp/ge_mcp.py --status`（人类可读）、`--status --json`（`{"servers":[...stale,alive],"http":{"port","healthy"}}`）、`--stop-http`。
- 编辑器 AI 面板「MCP 状态 / 活动流」由 `src/ai/McpMonitor.*` 增量读取上述文件；日志目录可用 `GE_MCP_LOG_DIR` 覆盖。

## 4. 工具清单（22 个）

| 工具 | 必需参数 | 说明 |
|---|---|---|
| `engine_info` | — | 引擎版本、路径、Python、当前工程状态。 |
| `project_open` | `path` | 打开/切换工程目录，校验 `project.geproj`。 |
| `project_get` | — | 读取当前工程清单（名称、启动场景等）。 |
| `scene_list` | — | 列出工程内场景文件。 |
| `scene_read` | `path` | 读取场景 JSON（节点树、组件、变换）。 |
| `node_find` | `scene`, `selector` | 按 uid / 路径 / 唯一名查找节点。 |
| `node_create` | `scene`, `name` | 创建节点，可带 `parent`、`kind`、`transform`、`components`。 |
| `node_delete` | `scene`, `selector` | 删除节点（写盘前校验结构）。 |
| `node_rename` | `scene`, `selector`, `name` | 重命名节点。 |
| `node_set_transform` | `scene`, `selector` | 设置 position/rotation/scale（可只传部分）。 |
| `component_add` | `scene`, `selector`, `type` | 添加组件，可直接给 `properties`。 |
| `component_set_property` | `scene`, `selector`, `type`, `property`, `value` | 修改组件属性；`property` 支持点路径嵌套，`index` 用于数组/多组件。 |
| `component_remove` | `scene`, `selector`, `type` | 移除组件（可用 `index` 指定第几个）。 |
| `file_read` | `path` | 读取工程内文本文件（限制在工程根内）。 |
| `file_write` | `path`, `content` | 写入工程内文本文件；UTF-8 无 BOM，拒绝路径逃逸。 |
| `asset_list` | — | 列出资源；可选 `path`、`pattern` 过滤。 |
| `lua_eval` | `code`/`file_path`, `load_scene`, `frames`, `timeout` | 执行 Lua 代码或脚本，回传输出与 `GE_LUA_RESULT`。`load_scene=true` 先预热工程起始场景（节点/预制体/挂载脚本可用）；`frames=N` 随后推进 N 帧 1/60s 无头仿真（隐含 `load_scene`），适合不用 QA 钩子直接驱动游戏逻辑。 |
| `run_tests` | — | 运行 C++ 单元测试；可选 `filter`、`timeout`。 |
| `run_smoke` | — | 运行 Golden UI 冒烟测试；可选 `timeout`。 |
| `export_game` | — | 调用打包管线；支持 `compress_pak`、`hide_console`、`verify_run`、`output_dir` 等。 |
| `read_logs` | — | 读取最新日志尾部；可选 `file`、`tail`。 |
| `ai_ask` | `prompt` | 向引擎内置 AI 助手提问；可选 `system`、`context`。默认离线确定性 Mock（不联网），配置 OpenAI 兼容 provider 后走 `/chat/completions`；返回 `reply/provider/model/offline`。 |

### ai_ask 与 AI 活动气泡

`ai_ask` 入参 `{prompt: string(必填), system?: string, context?: string}`，返回 `{ok, reply, provider, model, offline, config_path}`。

- 配置读取顺序：`--project`/`GE_PROJECT_ROOT` 工程根的 `ai_config.local.json`，其次引擎根 `ai_config.local.json`；格式与 `src/ai/AiConfig.*` 一致（`active_provider`、`providers[{id,type,model,base_url,api_key,api_key_env}]`、`request_timeout_sec`）。
- `type=="mock"`、无 active provider，或 OpenAI 兼容 provider 缺少 `base_url`/Key 时走离线 Mock：`[Mock AI] 收到：<prompt 摘要>…`，不联网；`type=="openai_compat"` 且配置齐全时用 stdlib `urllib.request` 调 `{base_url}/chat/completions`，失败返回 `ok:false` 友好 JSON，不抛异常。
- 每次调用写 `ai_request`（`ai_prompt`）与 `ai_response`（`ai_reply`，回复前 300 字摘要）两条活动事件到 `logs/mcp_activity.jsonl`，编辑器 AI 面板「MCP 状态/活动流」渲染为用户/助手对话气泡，新事件自动滚底。

```json
{"name": "ai_ask", "arguments": {"prompt": "帮我写一个 Lua 跳跃函数", "context": "玩家有 RigidBody2D，跳跃速度 600"}}
```

### 典型工作流

```text
1. project_open(path="D:/my-game")
2. scene_list()
3. node_create(scene="assets/scenes/main.gescene", name="Enemy",
               parent="Root", kind="Node2D",
               transform={"position":[100,200,0]},
               components=[{"type":"SpriteComponent"},
                           {"type":"BoxCollider2D"}])
4. component_set_property(scene=..., selector="Enemy",
                         type="SpriteComponent",
                         property="color", value=[1,0.3,0.3,1])
5. lua_eval(code="print(ge.version())")
6. run_tests()
7. export_game(hide_console=true, compress_pak=true, verify_run=true)
```

`node_create` / `component_add` / `component_set_property` 等写操作会在写盘前做结构校验：节点名非空、uid 唯一、变换为三个数、组件为对象数组、递归深度限制 64；写入采用临时文件 + `os.replace` 原子替换，UTF-8 无 BOM。

## 5. 打包选项

`export_game` 透传 `BuildConfig` 字段：

- `name`：工程名；
- `start_scene`：启动场景；
- `output_dir`：输出目录；
- `executable_name`：可执行文件名（仅允许字母数字、`_-.`）；
- `compress_pak`：压缩 pak；
- `verify_run`：打包后自动试跑；
- `hide_console`：**隐藏玩家运行时的 CMD 黑框**。该选项只改写打包副本 PE 的子系统字段（`CONSOLE=3` → `WINDOWS_GUI=2`），不会修改开发用的 `GERuntime.exe`；文件日志仍会落盘。

导出配置默认写到当前工程 `.mcp/export.gebuild`，日志在 `logs/` 下，可用 `read_logs` 读取。

## 6. 引擎搬家 / 换目录

1. 把整个引擎目录（含 `tools\mcp`、`scripts`、`build_agent`、`安装MCP.bat`、`启动MCP服务.bat`、`停止MCP服务.bat`）移动到新位置；
2. 在新位置双击 `安装MCP.bat`（或执行安装脚本），它会用新位置重新生成 `.mcp.json`；
3. 重启 Qoder / Trae / WorkBuddy，启用 `ge-engine`。
4. 豆包工作 HTTP 模式：先运行旧位置的 `停止MCP服务.bat`，再在新位置双击 `启动MCP服务.bat`；连接器 URL 不变。

因为 `ge_mcp.py` 从自身路径推导引擎根，并且自动搜索 `build*/bin`、`dist`、`builds` 等目录，所以 **只要重新跑一次安装脚本，不需要手改任何路径**。如果只想让某个独立的游戏工程使用新位置引擎，用 `-ProjectRoot "D:\my-game"` 运行安装脚本即可。

## 7. 故障排查

- **`Python 3.8+ not found`**：安装 Python 并勾选 Add to PATH，或安装时传 `-PythonExe <python.exe 完整路径>`。本机官方 3.12 路径为 `%LOCALAPPDATA%\Programs\Python\Python312\python.exe`。
- **`GEEditor.exe not found`**：先构建 `GEEditor`；或设置 `GE_EDITOR_EXE` 环境变量 / 重跑安装脚本传 `-EditorExe`。
- **MCP 启动后立即退出 / 客户端不显示工具**：查看客户端 MCP 日志或手动执行：

  ```powershell
  '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"cli","version":"1"}}}' | & "[python.exe]" "<引擎根>\tools\mcp\ge_mcp.py"
  ```

  应返回含 `serverInfo` 的 JSON-RPC 响应；`tools/list` 应返回 22 个工具。
- **中文乱码 / Lua 报 BOM 错误**：所有工程文本与 Lua 脚本使用 UTF-8 无 BOM。MCP 的 `file_write` 已按无 BOM 写入；外部编辑器另存时注意选择 UTF-8。
- **路径逃逸被拒绝**：`file_read/file_write` 只允许访问当前工程根内文件；这是安全限制，不是 bug。
- **工具超时**：调大 `GE_MCP_TIMEOUT`，或给 `run_tests` / `export_game` 传更长 `timeout`。
- **改了 `.gescene` 编辑器里看不到**：在编辑器里重新打开场景（或先关编辑器再让 AI 改）。

## 8. 已知限制

- 场景写盘是直接修改 `.gescene` JSON，不经过编辑器撤销栈；需要撤销时请在编辑器内操作或使用版本控制恢复。
- `lua_eval` 在无头 `GEEditor.exe --run-lua` 中执行，不进入渲染循环；可选 `load_scene=true` + `frames=N` 预热工程场景并推进 N 帧确定性仿真（1/60s/帧）。需要真实画面/鼠标键盘采集时请用 `run_smoke`、`--offscreen` 或直接运行。
- 打包图标与版本号资源编辑尚未提供（当前环境没有 VS `editbin`/资源编译器）；`hide_console` 已可用。
- MCP 服务器面向本地开发：默认 stdio；HTTP 模式仅绑定 `127.0.0.1`，不要改绑 `0.0.0.0` 暴露给不可信网络。

## 9. 测试

- 协议级：`tests/unit/TestMcpProtocol.cpp` 以进程方式启动服务器，验证 `initialize`、坏 JSON 恢复、`tools/list` 与必需工具；`tests/unit/TestMcpMonitor.cpp` 验证状态文件解析、stale 判定、活动流增量读取/轮转与 `--status --json` 输出；`tests/unit/TestAiInline.cpp` 覆盖行内 AI 状态机与 diff 构造。
- 安装冒烟：`scripts/install_mcp.ps1 -SmokeTest` / `安装MCP.bat` 会真实发送 `initialize + tools/list + engine_info` 并检查引擎版本输出；`-ListClients` / `-DryRun` 不写盘。
- 手动定位自检：从任意工作目录运行 `ge_mcp.py`，`engine_info` 的 `root_source` 应为 `script`，`editor_exe` 指向 `build_agent\bin\GEEditor.exe`。
- HTTP 自检：`启动MCP服务.bat` 启动后，访问 `http://127.0.0.1:8765/health` 应返回 JSON；`scripts/start_mcp_http.ps1 -Status` 打印健康与状态文件；对 `/mcp` POST `initialize` / `tools/list` / `tools/call engine_info` 应返回 200 JSON。

## 10. 豆包工作（Doubao Work）自定义连接器（HTTP 模式）

豆包工作「新建自定义连接器」只接受本地 HTTP URL，用内置 HTTP 模式即可：

1. 引擎根目录双击 **`启动MCP服务.bat`**（后台运行 `ge_mcp.py --http 8765`，只监听 `127.0.0.1`；可用 `-Port 8766` / `-Restart`；停止用 `停止MCP服务.bat` 或 `scripts\start_mcp_http.ps1 -Stop`）。
2. 豆包工作 → 新建自定义连接器：
   - 服务器名称：`GEngine`
   - 传输类型：`HTTP`
   - 服务器 URL：`http://127.0.0.1:8765/mcp`
   - 自定义 Headers：留空
3. 保存后应看到 22 个工具；对话里让 AI 调 `engine_info`，返回 `engine_version: "4.0.0"` 即成功。

细节与排错见 `docs\MCP使用手册.md` 第 4.1 节；HTTP 访问日志在 `build_agent\mcp_http.log`。