# GEngine 4.0 Profiler（性能 / 线程追踪）

GEngine 4.0 内置的轻量采样 Profiler，位于 `src/profiler/Profiler.h/.cpp`（ge_core），
编辑器面板位于 `src/editor/panels/ProfilerPanel.h/.cpp`（ge_editor，dock 窗口名
「性能 / 线程追踪」，i18n key `panel.profiler`）。

- 无锁/低开销：禁用时 `GE_PROFILE_SCOPE` 仅一次 relaxed 原子读 + 分支，不调用时钟、不分配内存。
- 每线程独立环形缓冲（默认 32768 事件/线程，满则覆盖最旧事件并计数 `dropped`），热路径无锁。
- 输出 **Chrome Trace JSON**（`chrome://tracing` / Perfetto 可直接打开）与 **Summary JSON**。
- 支持 C++ 作用域、Lua 行/调用钩子、多线程 lane、编辑器热点表/线程瀑布图/帧耗时柱状图。

## 1. 快速开始

### 编辑器面板

启动编辑器后，底部 dock 的「性能 / 线程追踪」标签页（与 Output/Debugger/Resources 同组）。
面板可见时会自动开始采样；也可点「开始采样 / 停止采样」。

- **开始采样**：启用 Profiler，并对已初始化的 LuaVM 安装行钩子。
- **导出 Chrome Trace**：写 `logs/profiler_trace.json`。
- **导出 Summary JSON**：写 `logs/profiler_summary.json`。
- 热点表按总耗时排序，列：函数名、类别、文件:行号、次数、总耗时 ms、自身耗时 ms、占比 %；
  点击行高亮。右侧为最近 60 帧柱状图与按线程分组的 200ms 瀑布图（颜色按类别哈希）。

### 命令行 / 无头运行

```powershell
# 启用采样，退出时（或达到 GE_PROFILE_FRAMES 帧时）自动导出到 logs/
$env:GE_PROFILE = "1"
.\build_agent\bin\GEEditor.exe --headless --benchmark --no-agent

# 指定 trace 路径（同时启用采样；summary 默认写到 logs/profiler_summary.json）
$env:GE_PROFILE_TRACE = "D:\out\my_trace.json"
$env:GE_PROFILE_FRAMES = "120"
.\build_agent\bin\GEEditor.exe --headless --no-agent
```

环境变量（在 `Profiler` 单例构造时读取一次）：

| 变量 | 说明 |
| --- | --- |
| `GE_PROFILE` | `1/true/on` 启用采样；未设置 `GE_PROFILE_TRACE` 时退出/达阈值自动导出默认路径。 |
| `GE_PROFILE_TRACE` | trace 输出路径；设置后即使未设 `GE_PROFILE` 也会启用采样与自动导出。 |
| `GE_PROFILE_FRAMES` | 达到该帧数（默认 120）后自动导出一次；`0`/非法值忽略。 |

默认导出路径（`paths::LogsDir()`，通常为 `<工程>/logs/`，目录不存在会自动创建）：

- `logs/profiler_trace.json`
- `logs/profiler_summary.json`

## 2. C++ 埋点 API

```cpp
#include "profiler/Profiler.h"

GE_PROFILE_SCOPE("my_scope");                 // 类别 "default"
GE_PROFILE_SCOPE_CAT("my_scope", "render");   // 指定类别
GE_PROFILE_FUNCTION();                        // __FUNCTION__ + __FILE__ + __LINE__

// 手动控制（Application 主循环已接好，一般无需直接调用）
Profiler::Get().BeginFrame();
Profiler::Get().EndFrame();
Profiler::Get().RegisterThread("resource-loader"); // 命名当前线程
Profiler::Get().SetEnabled(true / false);
Profiler::Get().Reset();                       // 清空环形缓冲与帧统计
Profiler::Get().ExportChromeTrace(path);
Profiler::Get().ExportSummaryJson(path);
Profiler::Get().ExportAllDefault();
```

事件结构 `ge::ProfileEvent`：

```cpp
struct ProfileEvent {
    const char* name;       // 宏事件指向字符串字面量；Lua 动态名走内部字符串池
    const char* cat;        // default / render / lua / app / script / bench ...
    const char* file;       // 源文件路径（宏为 __FILE__）
    const char* threadName;
    uint32_t tid;           // 内部线程序号（0 = main）
    int line;
    int depth;              // 线程内嵌套深度（0 = 最外层）
    int parentDepth;        // 父深度（-1 = 根）
    uint32_t frameIndex;
    uint64_t startUs;       // steady_clock 微秒时间戳
    uint64_t durUs;         // 持续时间（微秒；瞬时事件为 0）
};
```

### 已覆盖的关键路径（4.0.0）

- Application 主循环：`app.step_frame / app.update / app.render / app.present`，帧索引与自动导出。
- 脚本：`script.init / script.update / script.fixed_update / script.pre_render`，
  LuaVM `lua.update_scene / lua.fixed_update_scene / lua.render_scene / lua.run_string`。
- 渲染：`sprite.begin / sprite.draw / sprite.draw_uv / sprite.draw_world_uv /
  sprite.flush / sprite.end / sprite.hud_text`。
- Benchmark：`bench.nodes_1000 / bench.sprites_100 / bench.physics_200 / bench.texture_2mb`。
- 线程：`main`（Application）、`resource-loader`（ResourceManager 后台加载线程）；
  其它未显式注册的线程在首次记录时自动命名为 `thread-N`。

## 3. Lua 行追踪

`LuaVM::Initialize()` 时若 Profiler 已启用，会通过 `lua_sethook` 安装
`LUA_MASKLINE | LUA_MASKCALL | LUA_MASKRET` 钩子；面板「开始采样」也会对已初始化 VM
动态安装/移除钩子（`LuaVM::SetProfilerHook(bool)`）。

- LINE 事件：`name = "[lua] <file>:<line>"`，`cat = "lua"`，`file` 为去掉 `@` 前缀的脚本路径，
  `line` 为当前行号；CALL 事件记录函数名（`[lua] <func>`）。
- 钩子内只调用 C Lua API（`lua_getinfo`）与 C++ Profiler，不回调 Lua，避免递归。
- 行事件量较大，受每线程环形缓冲容量约束（满则覆盖最旧）。

## 4. 导出格式

### 4.1 Chrome Trace JSON（`logs/profiler_trace.json`）

```json
{
  "traceEvents": [
    {
      "ph": "X",
      "name": "app.update",
      "cat": "app",
      "pid": 1,
      "tid": 0,
      "ts": 123456789,
      "dur": 1234,
      "args": { "file": "src/core/Application.cpp", "line": 230, "depth": 1 }
    }
  ]
}
```

- `ts/dur` 单位微秒；`tid` 为 Profiler 内部线程序号（与 Summary 的 `by_thread[].tid` 一致）。
- 可直接拖入 <https://ui.perfetto.dev> 或 `chrome://tracing`。

### 4.2 Summary JSON（`logs/profiler_summary.json`）

```json
{
  "format": "gengine-profiler-summary/1",
  "engine": "GEngine",
  "version": "4.0.0",
  "total_events": 12345,
  "frames": { "count": 120, "avg_ms": 16.2, "max_ms": 22.1, "min_ms": 15.8 },
  "by_category": { "app": { "count": 480, "total_ms": 120.3 } },
  "by_thread": [ { "tid": 0, "name": "main", "events": 9000, "dropped": 0, "total_ms": 110.0 } ],
  "hotspots": [
    { "name": "app.update", "cat": "app", "file": "src/core/Application.cpp", "line": 230,
      "count": 120, "total_ms": 80.1, "max_ms": 1.2, "avg_ms": 0.668, "self_ms": 12.3, "pct": 66.5 }
  ],
  "functions": [ /* 全部 name+file+line 聚合，结构同 hotspots */ ]
}
```

聚合键为 `name + file + line`；`self_ms = dur - 直接子作用域 dur 之和`（按线程 depth 栈计算）；
`pct = total_ms / 全部作用域总时长 × 100`。`hotspots` 为按 `total_ms` 降序的前 50 项，
`functions` 为全部聚合项。

## 5. GEngine-CLI `trace` 子命令读取约定

默认读取 `logs/profiler_trace.json`，每事件字段：

```
{ name, cat, tid, ts, dur, args: { file, line, depth } }
```

CLI 可直接解析 `traceEvents` 数组，按 `tid` 分 lane、按 `ts/dur` 画瀑布；
Summary 可读取 `hotspots` / `by_category` / `by_thread` / `frames`。

## 6. 限制与注意事项

- 环形缓冲为**每线程**固定容量（默认 32768 事件），高频 Lua 行事件在长会话中可能覆盖旧事件；
  `dropped` 计数可在 Summary 的 `by_thread[].dropped` 与面板线程信息中查看。
- 事件时间戳为 `steady_clock` 微秒（进程内单调），不同机器的绝对 `ts` 不可跨进程比较。
- 环形回绕后 depth 栈的 self-time 为尽力计算（被覆盖的旧作用域可能导致少量偏差）。
- `GE_PROFILE_FRAMES` 自动导出在 Application 主循环 `EndFrame` 中触发；`--benchmark` 模式
  不经过 Application::Run，Benchmark 结束时若启用采样会显式 `ExportAllDefault()`。
- 面板在 dock 标签未激活时不绘制内容；设置 `GE_PROFILE=1` 启动时前 60 帧会自动聚焦该标签，
  便于无头截图。
- 未显式 `RegisterThread` 的后台线程（如 AI 线程）会以 `thread-N` 自动命名；
  如需友好名称，在该线程入口调用 `Profiler::Get().RegisterThread("...")`。
- 从 4.0 之前版本升级时，旧 `editor_layout.ini` 不含「性能 / 线程追踪」dock 节点，面板可能以浮动小窗恢复；
  面板在首帧检测到未停靠时会自动放大到 1240×760，也可通过编辑器菜单「重置布局」恢复默认底部 dock。
- 面板可见且用户未手动点「停止采样」时会自动开始采样并对已初始化的 LuaVM 安装行钩子；手动停止后不再自动重启。
- 离屏截图验证（`agent_shot.ps1 -Workspace 0 -EnvVars GE_PROFILE=1`）：
  `build_agent/_shots/profiler/frame_00011.png`，面板 dock 于底部标签页，热点表/帧柱图/线程瀑布可见。
