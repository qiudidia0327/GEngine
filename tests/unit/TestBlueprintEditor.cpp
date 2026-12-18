#include "GE_Test.h"

#include "editor/blueprint_editor/BlueprintEditor.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <string>

using namespace ge;

GE_TEST(blueprint_editor, add_move_remove_with_undo) {
    BlueprintEditor ed;
    ed.NewGraph("TestBP");
    GE_CHECK(ed.Graph().Nodes().empty());
    GE_CHECK_FALSE(ed.IsDirty());

    // Snap to 16px grid.
    float x = 70.0f, y = 101.0f;
    BlueprintEditor::SnapPosition(x, y);
    GE_CHECK_NEAR(x, 64.0f, 1e-4f);
    GE_CHECK_NEAR(y, 96.0f, 1e-4f);

    BlueprintNode* start = ed.AddNode("flow.start", 13.0f, 27.0f);
    GE_CHECK_NOT_NULL(start);
    GE_CHECK_NEAR(start->x, 16.0f, 1e-4f);
    GE_CHECK_NEAR(start->y, 32.0f, 1e-4f);
    GE_CHECK(ed.IsDirty());
    const std::string startId = start->id;
    GE_CHECK_EQ(ed.SelectedNodeId(), startId);

    BlueprintNode* delay = ed.AddNode("flow.delay", 200.0f, 32.0f);
    GE_CHECK_NOT_NULL(delay);
    const std::string delayId = delay->id;
    GE_CHECK(ed.AddNode("no.such.type", 0.0f, 0.0f) == nullptr); // rejected, no crash

    // Link + pin editing.
    GE_CHECK(ed.AddLink({startId, "then", delayId, "exec"}));
    GE_CHECK_FALSE(ed.AddLink({startId, "then", delayId, "exec"})); // duplicate rejected
    GE_CHECK_FALSE(ed.AddLink({startId, "then", delayId, "duration"})); // type mismatch rejected
    GE_CHECK_EQ(ed.Graph().Links().size(), static_cast<size_t>(1));
    GE_CHECK(ed.SetPinValue(delayId, "duration", BlueprintValue::Float(0.25)));
    GE_CHECK_FALSE(ed.SetPinValue(delayId, "no_such_pin", BlueprintValue::Float(1.0)));

    // Move via undoable command.
    GE_CHECK(ed.SetNodePosition(delayId, 320.0f, 128.0f));
    GE_CHECK_NEAR(ed.Graph().FindNode(delayId)->x, 320.0f, 1e-4f);

    // Undo chain: move, pin value, link, add delay, add start.
    GE_CHECK(ed.Undo().Undo()); // move
    GE_CHECK_NEAR(ed.Graph().FindNode(delayId)->x, 208.0f, 1e-4f); // 200 snapped to 16px grid
    GE_CHECK(ed.Undo().Undo()); // pin value
    GE_CHECK_NEAR(ed.Graph().FindNode(delayId)->FindInput("duration")->value.AsFloat(), 0.5, 1e-6);
    GE_CHECK(ed.Undo().Undo()); // link
    GE_CHECK_EQ(ed.Graph().Links().size(), static_cast<size_t>(0));
    GE_CHECK(ed.Undo().Undo()); // delay node
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(1));
    GE_CHECK(ed.Undo().Undo()); // start node
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(0));

    // Redo all five steps restores everything.
    for (int i = 0; i < 5; ++i) GE_CHECK(ed.Undo().Redo());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(2));
    GE_CHECK_EQ(ed.Graph().Links().size(), static_cast<size_t>(1));
    GE_CHECK_NEAR(ed.Graph().FindNode(delayId)->FindInput("duration")->value.AsFloat(), 0.25, 1e-6);
    GE_CHECK_NEAR(ed.Graph().FindNode(delayId)->x, 320.0f, 1e-4f);

    // Removing a linked node and undoing restores node + its links.
    GE_CHECK(ed.RemoveNode(delayId));
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(ed.Graph().Links().size(), static_cast<size_t>(0));
    GE_CHECK(ed.Undo().Undo());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(2));
    GE_CHECK_EQ(ed.Graph().Links().size(), static_cast<size_t>(1));
    GE_CHECK_NOT_NULL(ed.Graph().FindNode(delayId));
}

GE_TEST(blueprint_editor, copy_paste_clipboard_and_snap) {
    BlueprintEditor ed;
    ed.NewGraph("Clip");
    BlueprintNode* start = ed.AddNode("flow.start", 32.0f, 32.0f);
    GE_CHECK_NOT_NULL(start);
    GE_CHECK_FALSE(ed.CopySelected() == false);
    GE_CHECK(ed.CanPaste());
    const std::string originalId = ed.SelectedNodeId();
    GE_CHECK(ed.Paste());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(2));
    const std::string pastedId = ed.SelectedNodeId();
    GE_CHECK(pastedId != originalId);
    const BlueprintNode* pasted = ed.Graph().FindNode(pastedId);
    GE_CHECK_NOT_NULL(pasted);
    GE_CHECK_NEAR(pasted->x, 64.0f, 1e-4f); // 32 + 32 offset, snapped to 16 grid
    GE_CHECK_NEAR(pasted->y, 64.0f, 1e-4f);
    GE_CHECK_EQ(pasted->type, std::string("flow.start"));
    // Repeated paste cascades.
    GE_CHECK(ed.Paste());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(3));
    GE_CHECK(ed.Undo().Undo());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(2));
    GE_CHECK(ed.Undo().Undo());
    GE_CHECK_EQ(ed.Graph().Nodes().size(), static_cast<size_t>(1));
}

GE_TEST(blueprint_editor, variables_preview_and_save_load) {
    BlueprintEditor ed;
    ed.NewGraph("Roundtrip");
    GE_CHECK(ed.AddVariable("msg", PinType::String, BlueprintValue::String("")));
    GE_CHECK_FALSE(ed.AddVariable("", PinType::Float, BlueprintValue::Float(0.0)));

    BlueprintNode* start = ed.AddNode("flow.start", 0.0f, 0.0f);
    BlueprintNode* setVar = ed.AddNode("var.set", 0.0f, 64.0f);
    BlueprintNode* constStr = ed.AddNode("const.string", 0.0f, 128.0f);
    BlueprintNode* print = ed.AddNode("debug.print", 0.0f, 192.0f);
    BlueprintNode* getVar = ed.AddNode("var.get", 0.0f, 256.0f);
    const std::string startId = start->id;
    const std::string setVarId = setVar->id;
    const std::string constId = constStr->id;
    const std::string printId = print->id;
    const std::string getVarId = getVar->id;

    GE_CHECK(ed.SetPinValue(constId, "value", BlueprintValue::String("hello blueprint")));
    GE_CHECK(ed.SetPinValue(setVarId, "name", BlueprintValue::String("msg")));
    GE_CHECK(ed.SetPinValue(getVarId, "name", BlueprintValue::String("msg")));
    GE_CHECK(ed.AddLink({startId, "then", setVarId, "exec"}));
    GE_CHECK(ed.AddLink({constId, "value", setVarId, "value"}));
    GE_CHECK(ed.AddLink({setVarId, "then", printId, "exec"}));
    GE_CHECK(ed.AddLink({getVarId, "value", printId, "message"}));

    // Run preview executes the graph and captures print output.
    ed.RunPreview();
    GE_CHECK_EQ(ed.PreviewLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(ed.PreviewLog()[0], std::string("hello blueprint"));

    // Save / load roundtrip keeps graph, variables and dirty flag semantics.
    const std::string path = fs::JoinPath(paths::BuildTmpDir(), "unit_bp_editor/test.gebp");
    fs::RemoveFile(path);
    GE_CHECK(ed.SaveToFile(path));
    GE_CHECK_FALSE(ed.IsDirty());
    GE_CHECK_EQ(ed.FilePath(), path);

    BlueprintEditor loaded;
    GE_CHECK(loaded.LoadFromFile(path));
    GE_CHECK_EQ(loaded.Graph().Name(), std::string("Roundtrip"));
    GE_CHECK_EQ(loaded.Graph().Nodes().size(), static_cast<size_t>(5));
    GE_CHECK_EQ(loaded.Graph().Links().size(), static_cast<size_t>(4));
    GE_CHECK_EQ(loaded.Graph().Variables().size(), static_cast<size_t>(1));
    loaded.RunPreview();
    GE_CHECK_EQ(loaded.PreviewLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(loaded.PreviewLog()[0], std::string("hello blueprint"));
    GE_CHECK_FALSE(loaded.LoadFromFile("does/not/exist.gebp"));
    fs::RemoveFile(path);
}
