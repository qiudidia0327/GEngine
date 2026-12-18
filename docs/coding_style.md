# 编码规范

1. 语言标准：C++17，禁止编译器专属扩展（`-std=c++17`，MSVC `/permissive-`）。
2. 命名：类型 `PascalCase`，函数/变量 `camelCase`，成员变量 `m_camelCase`，常量 `kPascalCase`，宏 `GE_UPPER_SNAKE`，文件名与类型同名（`Logger.h/.cpp`）。
3. 头文件分离：声明放 `.h`，实现放 `.cpp`；头文件自包含（`#pragma once` + 所需 include）。
4. 内存：优先值语义与 `std::unique_ptr`；明确所有权用 `std::unique_ptr`，非拥有用裸指针/引用；禁止裸 `new/delete`。
5. 日志：使用 `GE_INFO/GE_WARN/GE_ERROR` + `ge::ErrorCode`；禁止 `printf` 调试残留；错误必须带错误码。
6. 注释：英文或中文均可，解释「为什么」而非「是什么」；公共头文件写清契约。
7. 格式：4 空格缩进，列宽 100，左大括号不换行（与仓库现有代码一致）；`.clang-format` 为准。
8. 依赖单向：禁止循环依赖；核心层（core/scene/scripting/blueprint）不得 include `editor/` 或 ImGui。
9. API 参数校验：暴露给 Lua / 蓝图 / AI 的接口必须校验参数，非法参数 Warn 并安全返回。
10. 文档：每阶段更新 `ROADMAP.md`、`CHANGELOG.md`、`ARCHITECTURE.md`（ADR）；维护 `docs/lua_api.md`、`docs/blueprint_nodes.md`、`docs/ai_agent.md`。
11. 所有 ImGui 面板代码只放 `src/editor/`，颜色/圆角/间距统一来自 `GodotTheme`，禁止散落硬编码颜色。
12. AI 相关代码：网络 IO 绝不在主线程；跨线程结果用队列回主线程；API Key 不写日志、不进 git。
13. 任何会写工程文件的操作（脚本、场景、蓝图）必须构造 `ICommand` 并走 `UndoStack`。
14. 编辑器功能默认「编辑器可用、运行时可不链接」（`editor/`、`ai_panel` 不进 `GERuntime`）。
15. 平台专属代码（`Windows.h` / WinHTTP / MiniDump）只允许出现在 `src/platform/` 与构建脚本中。
