# GEngine MCP 使用手册

> 让 Qoder / Trae / WorkBuddy / Claude / 豆包工作 等任意支持 MCP 的 AI 客户端直接操作 GEngine：
> 开工程、建节点、加组件、改属性、写 Lua、跑单测、跑 UI 冒烟、打包导出、读日志。
> 零第三方依赖（只用 Python 3.8+ 标准库），不装包、不联网、不写死引擎路径。
> 两种传输方式：**stdio**（Qoder / Trae / WorkBuddy 等）和 **HTTP**（豆包工作「自定义连接器」，仅监听 127.0.0.1）。

---

## 1. 它是怎么工作的（30 秒看懂）

```
你的 AI 客户端 (Qoder / Trae / WorkBuddy)
        │  stdio + JSON-RPC 2.0
        ▼
ge_mcp.py  ──►  GEEditor.exe --run-lua / 测试 / 打包   （无头命令）
           ──►  .gescene 场景 JSON（原子写盘）
           ──►  .lua / .gescript / 工程文本文件
```

- MCP 服务器就是引擎目录里的一个 Python 脚本：`<引擎根>\tools\mcp\ge_mcp.py`
- 引擎根由脚本自身位置自动推导：`Path(__file__).resolve().parents[2]`（`tools\mcp\ge_mcp.py` 向上两级），**不需要配置路径**
- stdio 模式：由 AI 客户端以**子进程**方式拉起，通过 stdin/stdout 通信，**不需要你手动启动、不需要开端口**
- HTTP 模式（豆包工作「自定义连接器」用）：双击 `启动MCP服务.bat`，脚本在后台监听 `http://127.0.0.1:8765/mcp`（Streamable HTTP，POST JSON-RPC），只允许本机访问
- 日志只走 stderr（HTTP 模式另写 `build_agent\mcp_http.log`），stdio 下 stdout 只回 JSON-RPC，所以客户端里不会出现乱码干扰

---

## 2. 前置检查（30 秒）

| 检查项 | 要求 | 怎么确认 |
|---|---|---|
| Python | 3.8 及以上 | 终端执行 `python --version`；没有就去 https://www.python.org/downloads/ 装，安装时勾 **Add python.exe to PATH**（本机官方 3.12 在 `%LOCALAPPDATA%\Programs\Python\Python312\python.exe`） |
| 编辑器可执行 | 已构建 | 引擎根下 `build_agent\bin\GEEditor.exe` 存在 |
| 运行时 | 可选 | `build_agent\bin\GERuntime.exe` 存在（试跑/导出验证用） |
| 引擎目录 | 任意位置 | 脚本按自身路径定位；引擎搬家后重新运行安装脚本即可 |

> 没装 Python？Qoder / Trae / WorkBuddy 启动 MCP 时找不到解释器就会「服务器起不来」。
> 装好正式 Python 后，**重新双击 `安装MCP.bat`（或重跑第 3 步的安装命令）**，让 `.mcp.json` 指向新 Python。

---

## 3. 一键安装（推荐）

### 最省事：双击 `安装MCP.bat`

在引擎根目录双击 **`安装MCP.bat`**，按菜单选择：

1. **默认 auto**：写工程根 `.mcp.json`（豆包/Qoder/Trae/WorkBuddy/Claude Code 共用），并自动合并已检测到的 Claude Desktop / Cursor / Windsurf / VS Code 配置；
2. **全部客户端 all**：写入所有支持的客户端配置；
3. **仅工程 .mcp.json**：只写豆包/Qoder/Trae/WorkBuddy/Claude Code 共用的工程配置；
4. **列出支持的客户端**（`-ListClients`，不写盘）；
5. 退出。

bat 会自动找 Python（优先 `%LOCALAPPDATA%\Programs\Python\Python312\python.exe`，其次 PATH 和其他常见目录），调用 `scripts\install_mcp.ps1`，自动找 `GEEditor.exe`，并在选择 1/2/3 时执行 `initialize + tools/list + engine_info` 冒烟；失败时停在窗口显示原因（`pause`）。带参数运行 bat 时会直接透传给 ps1（例如 `安装MCP.bat -Client cursor -DryRun`）。

### 或：命令行（可在任意目录执行）

```powershell
# 默认 auto：工程 .mcp.json + 已检测到的全局客户端
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client auto -SmokeTest

# 列出所有客户端、配置路径与检测状态（不写盘）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -ListClients

# 只预览将要写入的 JSON，不落地
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client all -DryRun
```

> 上面路径请换成实际引擎根，例如 `<盘符>:\<引擎目录>\scripts\install_mcp.ps1`。
> 脚本只用 `$PSScriptRoot` 推导引擎根，**在哪个当前目录运行都可以**。

脚本会：

1. 自动找 `python.exe`（PATH 里的 python/python3/py → 常见安装目录（含 Python312）→ CMake 缓存 → 兜底）
2. 自动找 `GEEditor.exe`（`build_agent\bin`、`build\bin`、`build\*\Debug|Release`、`dist` 等）
3. 按 `-Client` 选择目标，合并写入对应 JSON（**保留其他 MCP 服务器**，不覆盖别人的条目；UTF-8 无 BOM）
4. `-SmokeTest` 做一次 `initialize + tools/list + engine_info` 自检，看到 **`[mcp] smoke test OK`** 即成功

`-Client` 取值与写入位置（全部统一 **STDIO**：`command` = python 绝对路径，`args` = `[ge_mcp.py 绝对路径, "--project", 工程根]`）：

| Client | 写入文件 | 顶层格式 |
|---|---|---|
| `doubao` / `qoder` / `trae` / `workbuddy` / `claude-code` | `<工程根>\.mcp.json` | `mcpServers` |
| `claude` | `%APPDATA%\Claude\claude_desktop_config.json` | `mcpServers` |
| `cursor` | `%USERPROFILE%\.cursor\mcp.json` | `mcpServers` |
| `windsurf` | `%USERPROFILE%\.codeium\windsurf\mcp_config.json` | `mcpServers` |
| `vscode` | `<工程根>\.vscode\mcp.json` | `servers` |
| `all` | 以上全部（同路径去重） | 对应格式 |
| `auto`（默认） | 工程 `.mcp.json` + 探测到的 claude/cursor/windsurf/vscode | 对应格式 |

常用参数：

```powershell
# 手动指定路径（自动搜索失败时）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" `
  -PythonExe "C:\Users\你\AppData\Local\Programs\Python\Python312\python.exe" `
  -EditorExe "<引擎根>\build_agent\bin\GEEditor.exe" -Client auto -SmokeTest

# 给另一个独立游戏工程生成配置（args 里带 --project）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" `
  -ProjectRoot "D:\my-game" -Client doubao -SmokeTest

# 合并进 Claude Desktop（auto 模式下也会自动探测；-Global 为旧参数别名）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client claude -SmokeTest

# 只看不改
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -Client all -DryRun
```

生成的 `<工程根>\.mcp.json` 长这样（`<引擎根>` 和用户名以你机器实际为准）：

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

说明：

- **`--project <工程根>` 由安装脚本统一写入 args**，`ge_mcp.py` 启动时即切换到该工程；`ge_mcp.py` 同时会从自身路径推导引擎根并自动搜索 `GEEditor.exe` / `GERuntime.exe`。
- 只有显式传了 `-EditorExe` 时才写入可选的 `env.GE_EDITOR_EXE`；其余环境变量不需要。
- `command` 也可以填 `"python"`（前提是 Python 已加入 PATH）；填实际 `python.exe` 绝对路径更稳。
- JSON 里反斜杠必须写成 `\\`；`args[0]` 必须是 `ge_mcp.py` 的真实路径。
- VS Code 使用 `"servers"` 顶层键（不是 `mcpServers`），安装脚本会自动切换格式。

---

## 4. 在各客户端里接入（统一 STDIO）

所有客户端都吃同一套 stdio 字段：`command` = python 绝对路径，`args` = `[ge_mcp.py 绝对路径, "--project", 工程根]`。安装脚本 `-Client <id>` 会自动写到对应文件；手动配置时按下表位置合并 `ge-engine` 条目即可（保留其它 server）。

| 客户端 | 配置文件 / 入口 | 顶层键 |
|---|---|---|
| **豆包工作 / Qoder / Trae / WorkBuddy / Claude Code** | 工程根 `.mcp.json`（在客户端里打开该工程目录即自动读取；也可在 MCP 设置里手动粘贴） | `mcpServers` |
| **Claude Desktop** | `%APPDATA%\Claude\claude_desktop_config.json` | `mcpServers` |
| **Cursor** | `%USERPROFILE%\.cursor\mcp.json` | `mcpServers` |
| **Windsurf** | `%USERPROFILE%\.codeium\windsurf\mcp_config.json` | `mcpServers` |
| **VS Code** | 工程根 `.vscode\mcp.json`（或用户级 `settings.json` 的 `chat.mcp.servers`） | `servers` |

**Claude Desktop / Cursor / Windsurf（`mcpServers` 格式）**：

```json
{
  "mcpServers": {
    "ge-engine": {
      "command": "C:\\Users\\<你>\\AppData\\Local\\Programs\\Python\\Python312\\python.exe",
      "args": [
        "D:\\engine-poject\\tools\\mcp\\ge_mcp.py",
        "--project",
        "D:\\engine-poject"
      ]
    }
  }
}
```

**VS Code（`servers` 格式，工程根 `.vscode\mcp.json`）**：

```json
{
  "servers": {
    "ge-engine": {
      "type": "stdio",
      "command": "C:\\Users\\<你>\\AppData\\Local\\Programs\\Python\\Python312\\python.exe",
      "args": [
        "D:\\engine-poject\\tools\\mcp\\ge_mcp.py",
        "--project",
        "D:\\engine-poject"
      ]
    }
  }
}
```

> Qoder / Trae / WorkBuddy / 豆包工作 / Claude Code 共用工程根 `.mcp.json`；在客户端 **MCP 设置 → 添加（Add MCP Server）→ stdio / 手动 JSON** 粘贴上面 `mcpServers` 里的 `ge-engine` 条目，保存后**重启客户端**并启用。

**接入成功的标志**：客户端 MCP 列表里 `ge-engine` 显示已连接 / 绿点，并且工具数 **22 个**（能看到 `engine_info`、`export_game` 等）。

> 如果客户端在「添加」时要求填 JSON，完整可复制的例子见 `tools\mcp\mcp.json.example`。

### 4.2 运行状态与实时活动日志（编辑器 AI 面板 / CLI）

`ge_mcp.py` 启动后会在 `<引擎根>\logs\` 下写两类文件，编辑器 AI 面板的「MCP 状态 / 活动流」区域会自动读取：

**1) 状态文件 `logs\mcp_status\<pid>.json`**（每个运行中的服务一个，5 秒心跳，退出时自动删除）：

```json
{
  "pid": 12345,
  "transport": "stdio",
  "host": "",
  "port": null,
  "client": "qoder",
  "project_root": "D:\\engine-poject",
  "started_at": 1797850000.0,
  "last_heartbeat": 1797850010.0,
  "call_count": 7,
  "last_call": { "tool": "node_create", "ok": true, "ts": 1797850009.1, "duration_ms": 120 },
  "version": "0.1.0"
}
```

- `transport`：`stdio` 或 `http`；HTTP 模式另含 `host`/`port`。
- `client`：HTTP 读请求头 `X-MCP-Client` 或 `?client=`；stdio 读 `--client` 参数 / `GE_MCP_CLIENT` 环境变量，默认 `mcp-client`；`initialize` 的 `clientInfo.name` 也会更新它。
- 心跳超过 30 秒视为 `stale`（编辑器显示「过期」）。

**2) 活动事件流 `logs\mcp_activity.jsonl`**（追加式单行 JSON，超过 5MB 自动轮转为 `mcp_activity.jsonl.1`）：

```json
{"ts":1797850009.1,"pid":12345,"transport":"stdio","client":"qoder","kind":"tool_call","tool":"node_create","ok":null,"duration_ms":null,"summary":"{...}"}
{"ts":1797850009.2,"pid":12345,"transport":"stdio","client":"qoder","kind":"tool_result","tool":"node_create","ok":true,"duration_ms":120,"summary":"{...}"}
```

- `kind`：`tool_call` / `tool_result` / `error`；若工具名命中 AI 特征（`ai_*`、`ask_ai`、`chat`、`complete`、`inline`），额外写 `ai_request`（prompt 摘要）与 `ai_response`（回复摘要），编辑器活动流以对话气泡显示。
- 编辑器侧 `McpMonitor` 增量读取（记录 offset，单帧限量），保留最近 200 条；日志目录可用环境变量 `GE_MCP_LOG_DIR` 覆盖（编辑器与 `ge_mcp.py` 同时生效）。

**3) CLI 查询**：

```powershell
# 人类可读快照（服务器列表 + HTTP 健康）
python tools\mcp\ge_mcp.py --status

# JSON 快照：{"servers":[{...状态字段, stale, alive}], "http":{"port":8765,"healthy":true}}
python tools\mcp\ge_mcp.py --status --json

# 停止状态目录里记录的 HTTP 服务（按 pid 结束进程并清理状态文件）
python tools\mcp\ge_mcp.py --stop-http

# 查看 HTTP 服务健康 + 状态文件（等价于双击 查看MCP状态.bat）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\start_mcp_http.ps1 -Status
```

编辑器 AI 面板（Workspace 5 / AI 停靠面板）新增「MCP 状态 / 活动流」折叠区：每个 server 显示传输方式、PID、端口、客户端、工程、版本、心跳秒数、最近调用（工具/耗时/ok）与调用计数；活动流实时滚动，`ai_request`/`ai_response` 显示为气泡；空状态提示一键启动/安装；按钮提供 **刷新 / 启动 HTTP MCP / 停止 HTTP / 安装到客户端**（隐藏调用对应 ps1）。

### 4.2 豆包工作（Doubao Work）桌面端：自定义 HTTP 连接器

豆包工作的「新建自定义连接器」弹窗只接受 **本地 HTTP URL**（没有 stdio 的命令/参数格），所以要给 `ge_mcp.py` 开 HTTP 模式——引擎已内置，**一键启动**：

**第 1 步：启动本地 MCP 服务（只需做一次，除非重启电脑）**

在引擎根目录双击 **`启动MCP服务.bat`**。它会：

- 用 Python 在后台（`pythonw`，无黑框）启动 `tools\mcp\ge_mcp.py --http 8765`；
- 等待健康检查通过后打印 `[OK] ... http://127.0.0.1:8765/mcp`；
- 如果已经在运行，直接提示 already running，不会重复开。

> **用 Windows 安装包安装时**：在组件页勾选 `MCP AI 开发支持` 后，附加任务页会多出“在桌面创建‘GEngine MCP 一键启动’快捷方式”（默认勾选）。安装完成后直接双击桌面上的 **GEngine MCP 一键启动**，效果等同于双击安装目录里的 `启动MCP服务.bat`，等待 `/health` 通过即可在豆包工作里连接 `http://127.0.0.1:8765/mcp`。如果组件页没有勾选 MCP，附加任务页不会显示该项，也不会创建该桌面快捷方式；卸载时该快捷方式会被自动移除。

也可以命令行启动（任意目录）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\start_mcp_http.ps1"
# 换端口 / 重启 / 停止
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\start_mcp_http.ps1" -Port 8766 -Restart
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\start_mcp_http.ps1" -Stop
# 查看 /health 与 logs\mcp_status 状态快照（不启动服务）
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\start_mcp_http.ps1" -Status
# 或者直接双击 停止MCP服务.bat / 查看MCP状态.bat
```

> 启动脚本会等待 `/health` 就绪后才返回；`-Restart` 会先结束占用端口的旧进程再启动。

**第 2 步：在豆包工作里填连接器**

打开豆包工作 → 连接器 → **新建自定义连接器**，按下面填：

| 字段 | 填什么 |
|---|---|
| 服务器名称 * | `GEngine` |
| 传输类型 | `HTTP`（默认项，不用改） |
| 服务器 URL * | `http://127.0.0.1:8765/mcp` |
| 自定义 Headers | 留空，不用加 |

点 **保存**。连接成功后应能看到 **22 个工具**（`engine_info`、`scene_read`、`node_create`、`lua_eval`、`export_game` 等）。

**第 3 步：验证**

在对话里说一句：

> 用 GEngine 连接器的 `engine_info` 看看引擎状态

返回里有 `"engine_version": "4.2.0"` 和 `"engine_root"` 即成功。

**注意事项**

- 服务只监听 `127.0.0.1`（仅本机可访问，局域网/外网连不到），端口默认 `8765`；被占用时用 `启动MCP服务.bat -Port 8766`，URL 相应改成 `http://127.0.0.1:8766/mcp`。
- 这是「本地电脑可用」的连接器：豆包工作关掉再开通常还能连；**电脑重启或服务被关掉后**，再双击一次 `启动MCP服务.bat` 即可（停止用 `停止MCP服务.bat`）。
- 引擎搬家后：在新位置双击 `启动MCP服务.bat`（脚本靠 `$PSScriptRoot` 自定位，不用改任何路径），豆包工作里的 URL 不变。
- HTTP 服务与 stdio 共用同一套工具实现；两种方式可同时用（Qoder 走 stdio，豆包工作走 HTTP）。
- 日志：`<引擎根>\build_agent\mcp_http.log`；健康检查：浏览器打开 `http://127.0.0.1:8765/health` 能看到 JSON 即存活。

---

## 5. 连接自检（不依赖客户端）

想在接入前先确认服务器本身没坏，在 PowerShell（任意目录）执行：

```powershell
'{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"cli","version":"1"}}}' | & "<python.exe>" "<引擎根>\tools\mcp\ge_mcp.py"
```

看到包含 `"serverInfo"` 的 JSON 就是正常。

再测工具列表 + 引擎信息：

```powershell
$in = '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"cli","version":"1"}}}'
$in += "`n" + '{"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}}'
$in += "`n" + '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"engine_info","arguments":{}}}'
$in | & "<python.exe>" "<引擎根>\tools\mcp\ge_mcp.py"
```

返回里能看到 `ge-engine`、22 个工具名，以及 `engine_info` 里的 `engine_root`、`engine_version`（当前为 `4.2.0`）即 OK。

在 AI 客户端里也可以直接说一句验证：

> 用 ge-engine 的 `engine_info` 看看引擎状态

---

## 6. 22 个工具速查

| 分组 | 工具 | 必需参数 | 说明 |
|---|---|---|---|
| 基础 | `engine_info` | — | 引擎版本、路径、Python、当前工程状态 |
| 工程 | `project_open` | `path` | 打开/切换工程目录（校验 `project.geproj`） |
| 工程 | `project_get` | — | 读当前工程清单（名称、启动场景等） |
| 场景 | `scene_list` | — | 列出工程内场景文件 |
| 场景 | `scene_read` | `path` | 读取场景 JSON（节点树/组件/变换） |
| 节点 | `node_find` | `scene`, `selector` | 按 uid / 路径 / 唯一名查找节点 |
| 节点 | `node_create` | `scene`, `name` | 创建节点，可带 `parent`、`kind`、`uid`、`transform`、`components` |
| 节点 | `node_delete` | `scene`, `selector` | 删除节点（写盘前校验结构） |
| 节点 | `node_rename` | `scene`, `selector`, `name` | 重命名节点 |
| 节点 | `node_set_transform` | `scene`, `selector` | 设置 `position`/`rotation`/`scale`（可只传部分） |
| 组件 | `component_add` | `scene`, `selector`, `type` | 添加组件，可直接给 `properties` |
| 组件 | `component_set_property` | `scene`, `selector`, `type`, `property`, `value` | 改属性；`property` 支持点路径嵌套，`index` 指定第几个同类组件 |
| 组件 | `component_remove` | `scene`, `selector`, `type` | 移除组件（可带 `index`） |
| 文件 | `file_read` | `path` | 读工程内文本文件（限制在工程根内） |
| 文件 | `file_write` | `path`, `content` | 写工程内文本（UTF-8 无 BOM，拒绝路径逃逸） |
| 文件 | `asset_list` | — | 列资源，可选 `path`、`pattern` |
| 脚本 | `lua_eval` | `load_scene`, `frames`（可选） | 执行 `code` 或 `file_path`，回传输出与 `GE_LUA_RESULT`；`load_scene=true` 会先加载并预热工程起始场景（节点/预制体/挂载脚本可用），`frames=N` 在脚本执行后推进 N 帧 1/60s 确定性无头仿真 |
| 测试 | `run_tests` | — | 跑 C++ 单测，可选 `filter`、`timeout` |
| 测试 | `run_smoke` | — | 跑 Golden UI 冒烟，可选 `timeout` |
| 发布 | `export_game` | — | 打包管线：`compress_pak`、`hide_console`、`verify_run`、`output_dir` 等 |
| 日志 | `read_logs` | — | 读最新日志尾部，可选 `file`、`tail` |
| AI | `ai_ask` | `prompt` | 向引擎内置 AI 助手提问；可选 `system`、`context`。默认离线确定性 Mock，配置 OpenAI 兼容 provider 后走真实模型，返回 `reply/provider/model/offline` |

### 参数示例（AI 调用时用的 JSON 形状）

```json
// node_create：一次建节点 + 挂组件
{
  "scene": "assets/scenes/main.gescene",
  "name": "Enemy",
  "parent": "Root",
  "kind": "Node2D",
  "transform": {"position": [100, 200, 0]},
  "components": [
    {"type": "SpriteComponent"},
    {"type": "BoxCollider2D"}
  ]
}

// component_set_property：改颜色（RGBA 0~1）
{
  "scene": "assets/scenes/main.gescene",
  "selector": "Enemy",
  "type": "SpriteComponent",
  "property": "color",
  "value": [1, 0.3, 0.3, 1]
}

// lua_eval：无头执行 Lua（普通模式：不加载场景）
{"code": "print(ge.version()); GE_LUA_RESULT = 42"}

// lua_eval：场景模式——先加载工程起始场景，再运行脚本/推进帧（可访问节点、预制体与挂载脚本）
{"code": "print(ge.node_count(), ge.get_root() ~= nil)", "load_scene": true, "frames": 30}

// export_game：打包并隐藏 CMD 黑框
{
  "compress_pak": true,
  "hide_console": true,
  "verify_run": true,
  "output_dir": "builds/MyGame"
}

// ai_ask：向引擎内置 AI 助手提问（默认离线 Mock，不联网）
{
  "prompt": "帮我写一个 Lua 跳跃函数",
  "system": "你是 GEngine 脚本助手，只输出可直接运行的 Lua。",
  "context": "玩家节点上有 RigidBody2D，跳跃速度 600。"
}
```

### ai_ask：向引擎内置 AI 助手提问（含编辑器对话气泡）

`ai_ask` 是 MCP 侧的 AI 入口，入参：

| 字段 | 必需 | 说明 |
|---|---|---|
| `prompt` | 是 | 问题或修改要求 |
| `system` | 否 | 系统提示词（角色/约束） |
| `context` | 否 | 上下文文本（代码、日志、场景描述等） |

返回（MCP tool result 的文本为 JSON）：

```json
{
  "ok": true,
  "reply": "[Mock AI] 收到：帮我写一个 Lua 跳跃函数…",
  "provider": "mock",
  "model": "mock",
  "offline": true,
  "config_path": "D:\\engine-poject\\ai_config.local.json"
}
```

- **离线模式（默认）**：仓库根（或 `--project` 工程根）没有 `ai_config.local.json`、`active_provider` 对应 provider 的 `type` 为 `mock`，或 OpenAI 兼容 provider 缺少 `base_url`/API Key 时，返回确定性 Mock 回复，**不联网**。
- **真实模型模式**：在 `ai_config.local.json` 配置 `type: "openai_compat"`、`base_url`（如 `https://api.deepseek.com/v1`）、`model` 与 `api_key`（或 `api_key_env` 指向的环境变量，优先取环境变量），`ai_ask` 会用标准库 `urllib`  POST `{base_url}/chat/completions`，超时取 `request_timeout_sec`（默认 60 秒）；网络/鉴权失败时返回 `ok:false` 与友好错误文本，不会让 MCP 进程崩溃。
- **编辑器实时对话气泡**：每次调用都会向 `logs/mcp_activity.jsonl` 写两条事件——`kind="ai_request"`（`tool="ai_ask"`，`summary`/`ai_prompt` 为提问摘要）与 `kind="ai_response"`（`summary`/`ai_reply` 为回复摘要，最长 300 字展示）。编辑器 AI 面板底部「MCP 状态/活动流」会把它们分别渲染成「我（MCP 客户端）」与「AI 回复」对话气泡，活动流有新事件时自动滚动到底部。

---

## 7. 用自然语言驱动（最常用）

接入后不需要背工具名，直接对 AI 下指令即可，它会自己选工具：

- 「用 ge-engine 看看引擎状态和当前工程」
- 「打开工程 `D:\my-game`，读一下 `assets/scenes/main.gescene` 的节点树」
- 「在 Root 下建一个 `Boss`（Node2D，位置 960,300），加 Sprite 和 BoxCollider2D，颜色改成紫色」
- 「把 Player 的碰撞盒缩小 20%」
- 「写一段 Lua 放到 `scripts/hud.gelua`，按 F1 切换 FPS 显示，然后用 `lua_eval` 验证能编译」
- 「跑一遍单元测试，有挂的日志给我」
- 「打包 Dead Grid，压缩资源、隐藏控制台窗口、打包后自动试跑，完事把日志甩给我」
- 「读最新日志最后 100 行，看看刚才那次试跑为什么退出码非 0」

### 建议塞给 Qoder 的「项目规矩」（粘贴一次即可）

```text
你用 ge-engine MCP 开发这个游戏，遵守：
1. 改场景前先 scene_read 看一眼结构，写操作后重新读一遍确认。
2. 逻辑优先写 .gelua，用 lua_eval 验证；场景只放节点/组件/数值。
3. 改动完跑 run_tests；涉及 UI 或启动流程跑 run_smoke。
4. 打包用 export_game(compress_pak=true, hide_console=true, verify_run=true)，失败时读 read_logs。
5. 文本文件一律 UTF-8 无 BOM，路径用 / 或 \\。
```

---

## 8. 引擎搬家 / 换目录 / 独立游戏工程

**引擎搬到新位置：**

1. 移动整个引擎目录（包含 `tools\mcp`、`scripts`、`build_agent`、`安装MCP.bat`）；
2. 在新位置双击 `安装MCP.bat`；
3. 重启 AI 客户端并重新启用 `ge-engine`。

`ge_mcp.py` 用 `Path(__file__).resolve().parents[2]` 定位引擎根，并自动搜索 `build*/bin`、`build/*/Debug|Release`、`dist`、`builds`、`out` 等目录的 `GEEditor.exe` / `GERuntime.exe`，所以重新双击 bat 后不需要手改任何配置。打包产物在工程的 `dist\<工程名>` 目录，同样在自动搜索范围内。

**豆包工作 HTTP 模式搬家**：先 `停止MCP服务.bat` 停掉旧位置的进程，在新位置双击 `启动MCP服务.bat` 即可；豆包工作连接器里的 `http://127.0.0.1:8765/mcp` 不用改。换端口同步改 URL 即可。安装包创建的桌面“GEngine MCP 一键启动”快捷方式写的是安装时的绝对路径，若整体移动了安装目录，请在新位置重新运行安装包（或手动把快捷方式目标改到新目录的 `启动MCP服务.bat`，也可直接双击新位置的 `启动MCP服务.bat`）。

**给独立的游戏工程用：**

- 方式 1：对 AI 说“打开工程 `<绝对路径>`”（调用 `project_open`），本次会话生效；
- 方式 2：安装脚本加 `-ProjectRoot "<游戏工程目录>"`，会生成该工程的 `.mcp.json` 并在其中写入 `GE_PROJECT_ROOT`；
- 方式 3：手动在 MCP 客户端配置里加环境变量 `GE_PROJECT_ROOT=<游戏工程目录>`。

---

## 9. 环境变量与超时

所有环境变量都是**可选覆盖项**；不设置时走自动定位，不依赖当前工作目录：

| 变量 | 作用 | 默认 |
|---|---|---|
| `GE_PROJECT_ROOT` | 默认工程目录（含 `project.geproj`） | 脚本自身路径：`<引擎根>`（`parents[2]`） |
| `GE_EDITOR_EXE` | `GEEditor.exe` 绝对路径 | 自动搜 `build*/bin`、`build/*/Debug|Release`、`dist`、`builds`、`out` 等 |
| `GE_RUNTIME_EXE` | `GERuntime.exe` 绝对路径 | 优先与编辑器同目录，否则自动搜索 |
| `GE_MCP_TIMEOUT` | 单条命令超时秒数（导出另给 900s） | `300` |
| `GE_MCP_LOG_DIR` | 状态/活动日志目录（`mcp_status\`、`mcp_activity.jsonl`） | `<引擎根>\logs` |
| `GE_MCP_CLIENT` | stdio 模式默认客户端标签（也可用 `--client`） | `mcp-client` |
| `GE_MCP_HTTP_PORT` / `GE_MCP_HTTP_HOST` | 直接运行 `ge_mcp.py --http` 时的默认端口/绑定地址 | `8765` / `127.0.0.1` |

卡长时间任务（大项目跑全量测试/打包）：把 `GE_MCP_TIMEOUT` 调到 `1200`，或给 `run_tests`/`export_game` 传 `timeout`。

---

## 10. 常见问题（照做能解决 95%）

| 现象 | 原因 | 解决 |
|---|---|---|
| 双击 bat 后提示 `Python 3.8+ not found` | 系统没装 Python 或没加 PATH | 装 Python 3.8+ 勾 Add to PATH；确认 `%LOCALAPPDATA%\Programs\Python\Python312\python.exe` 存在 |
| 客户端里 `ge-engine` 显示失败 / 秒退 | `command` 指向的 python 不存在（比如复制了别人的配置） | 重新双击 `安装MCP.bat`；确认 `command` 路径 `Test-Path` 为 True |
| 报 `python 不是内部或外部命令` | 系统没装 Python 或没加 PATH | 装 Python 或让安装脚本写入实际 `python.exe` 绝对路径 |
| 工具数是 0 / 看不到工具 | 客户端没重启，或配置 JSON 语法错（反斜杠、尾逗号） | `Get-Content .mcp.json | ConvertFrom-Json` 校验，重启客户端重新启用 |
| `GEEditor.exe not found` | 还没构建，或编辑器在非常规目录 | 先构建出 `build_agent\bin\GEEditor.exe`；或安装脚本传 `-EditorExe` / 设置 `GE_EDITOR_EXE` |
| 引擎换目录后客户端连不上 | `.mcp.json` 里还是旧路径 | 在新位置双击 `安装MCP.bat`，重启客户端 |
| `lua_eval` 报 BOM / 乱码 | 脚本带 BOM | 用 `file_write` 写脚本（自动无 BOM），外部编辑器另存选 UTF-8 无 BOM |
| `路径逃逸被拒绝` | `file_read/file_write` 只允许工程根内 | 正常安全限制，把文件放进工程目录 |
| 打包/测试超时 | 默认 300s 不够 | 调大 `GE_MCP_TIMEOUT` 或传 `timeout` |
| 改了 `.gescene` 编辑器里看不到 | 编辑器缓存了旧场景 | 在编辑器里重新打开场景（或先关编辑器再让 AI 改） |

**手动诊断命令合集（把 `<引擎根>` 换成实际路径）：**

```powershell
# 1) 看配置是否合法
Get-Content "<引擎根>\.mcp.json" -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 6

# 2) 看配置里的 python / exe 是否真实存在
$c = Get-Content "<引擎根>\.mcp.json" -Raw | ConvertFrom-Json
Test-Path $c.mcpServers.'ge-engine'.command
Test-Path $c.mcpServers.'ge-engine'.args[0]

# 3) 重新安装并自检
powershell -NoProfile -ExecutionPolicy Bypass -File "<引擎根>\scripts\install_mcp.ps1" -SmokeTest -Force
```

---

## 11. 注意事项与限制

- **场景写盘是直接改 `.gescene` JSON**，不进编辑器撤销栈；改前留版本（或先备份 / git），改完在编辑器里刷新查看。
- **`lua_eval` 是无头执行**（`GEEditor.exe --run-lua`），不进渲染循环；需要画面/输入的逻辑请用 `run_smoke` 或真跑游戏。
- **`hide_console`** 只改打包副本的 PE 子系统（CONSOLE→WINDOWS_GUI），**不会动开发版 `GERuntime.exe`**；日志仍会落盘到文件。
- **打包图标 / 版本号自定义** 暂未提供（需要 VS 资源编辑工具）。
- 全部面向本地开发：stdio 或仅绑定 `127.0.0.1` 的 HTTP；不要把不可信客户端接到你的工程目录，也不要把 HTTP 服务改绑 `0.0.0.0` 暴露到局域网。
- 所有工程文本 / Lua 统一 **UTF-8 无 BOM**。

---

*文档位置：`docs\MCP使用手册.md`　｜　服务器实现：`tools\mcp\ge_mcp.py`　｜　安装脚本：`scripts\install_mcp.ps1`　｜　一键安装：`安装MCP.bat`　｜　HTTP 启动：`启动MCP服务.bat` / `scripts\start_mcp_http.ps1`（停止：`停止MCP服务.bat`，状态：`查看MCP状态.bat`）*