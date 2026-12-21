#pragma once

namespace ge::editor {

struct EditorContext;

// GESheet 事件表工作区：左侧挑节点，右侧用"当 [事件] 时，就 [动作…]"的表单编辑该节点的
// EventSheetComponent（新增 / 删除规则与动作、改参数，全部进入撤销重做栈）。
void DrawSheetWorkspace(EditorContext& ctx);

} // namespace ge::editor