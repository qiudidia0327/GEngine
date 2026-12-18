#include "GE_Test.h"

#include "blueprint/BlueprintGraph.h"
#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintSerializer.h"
#include "blueprint/BlueprintVM.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <string>
#include <vector>

using namespace ge;

namespace {

BlueprintPin* Pin(BlueprintGraph& g, const std::string& nodeId, const std::string& name) {
    BlueprintNode* n = g.FindNode(nodeId);
    if (n == nullptr) return nullptr;
    BlueprintPin* p = n->FindInput(name);
    if (p != nullptr) return p;
    return n->FindOutput(name);
}

void SetInput(BlueprintGraph& g, const std::string& nodeId, const std::string& pinName,
              const BlueprintValue& value) {
    BlueprintNode* n = g.FindNode(nodeId);
    GE_CHECK_NOT_NULL(n);
    BlueprintPin* p = n->FindInput(pinName);
    GE_CHECK_NOT_NULL(p);
    p->value = value;
}

void Link(BlueprintGraph& g, const std::string& from, const std::string& fromPin,
          const std::string& to, const std::string& toPin) {
    std::string why;
    const bool ok = g.AddLink({from, fromPin, to, toPin}, &why);
    GE_CHECK_MSG(ok, why.c_str());
}

} // namespace

GE_TEST(blueprint, registry_and_graph_validation) {
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    GE_CHECK(reg.Has("flow.start"));
    GE_CHECK(reg.Has("flow.branch"));
    GE_CHECK(reg.Has("flow.delay"));
    GE_CHECK(reg.Has("var.set"));
    GE_CHECK(reg.Has("var.get"));
    GE_CHECK(reg.Has("math.add"));
    GE_CHECK(reg.Has("debug.print"));
    const BlueprintNodeDef* branchDef = reg.Find("flow.branch");
    GE_CHECK_NOT_NULL(branchDef);
    GE_CHECK_EQ(branchDef->category, std::string("flow"));
    GE_CHECK_FALSE(branchDef->IsPure());
    GE_CHECK(reg.Find("math.add")->IsPure());
    const BlueprintNodeDef* deprecated = reg.Find("debug.log");
    GE_CHECK_NOT_NULL(deprecated);
    GE_CHECK(deprecated->deprecated);

    // Registry JSON export (used for docs/blueprint_nodes.md and AI context).
    const nlohmann::json doc = reg.ToJson();
    GE_CHECK_EQ(doc["api_version"].get<std::string>(), std::string("1.0"));
    GE_CHECK(doc["categories"].contains("flow"));
    GE_CHECK(doc["categories"].contains("math"));
    const std::string registryPath =
        fs::JoinPath(paths::EngineRoot(), "docs/blueprint_nodes_registry.json");
    GE_CHECK(fs::WriteTextFile(registryPath, doc.dump(2)));

    // ---- graph construction & validation ----
    BlueprintGraph g("Validation");
    BlueprintNode start = reg.MakeNode("flow.start");
    BlueprintNode* startN = g.AddNode(start);
    BlueprintNode* branchN = g.AddNode(reg.MakeNode("flow.branch"));
    BlueprintNode* addN = g.AddNode(reg.MakeNode("math.add"));
    GE_CHECK_EQ(startN->outputs.size(), static_cast<size_t>(1));
    GE_CHECK(branchN->FindInput("condition") != nullptr);
    GE_CHECK(branchN->FindOutput("true") != nullptr);

    std::string why;
    // Type mismatch: Float output -> Exec input is rejected.
    GE_CHECK_FALSE(g.AddLink({addN->id, "result", branchN->id, "exec"}, &why));
    GE_CHECK_FALSE(why.empty());
    // Exec output -> data input rejected too.
    GE_CHECK_FALSE(g.AddLink({startN->id, "then", branchN->id, "condition"}, &why));
    // Valid link accepted.
    GE_CHECK(g.AddLink({startN->id, "then", branchN->id, "exec"}, &why));
    // Duplicate rejected.
    GE_CHECK_FALSE(g.AddLink({startN->id, "then", branchN->id, "exec"}, &why));
    // Numeric widening Int -> Float allowed.
    BlueprintNode* ci = g.AddNode(reg.MakeNode("const.int"));
    GE_CHECK(g.AddLink({ci->id, "value", addN->id, "a"}, &why));
    // Missing nodes/pins rejected.
    GE_CHECK_FALSE(g.AddLink({"nope", "x", branchN->id, "exec"}, &why));
    GE_CHECK_FALSE(g.AddLink({startN->id, "nope", branchN->id, "exec"}, &why));

    std::vector<std::string> issues;
    GE_CHECK(g.Validate(&issues));
    GE_CHECK(issues.empty());

    // Removing a node also removes its links.
    const size_t linksBefore = g.Links().size();
    const std::string branchId = branchN->id; // copy before removal invalidates the node
    GE_CHECK(g.RemoveNode(branchId));
    GE_CHECK_EQ(g.Links().size(), linksBefore - 1);
    GE_CHECK_NULL(g.FindNode(branchId));
    GE_CHECK_EQ(g.LinksFrom(startN->id, "then").size(), static_cast<size_t>(0));
}

GE_TEST(blueprint, start_branch_and_delay_flow) {
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    BlueprintGraph g("FlowTest");
    g.AddVariable({"flag", PinType::Bool, BlueprintValue::Bool(true)});
    g.AddVariable({"path", PinType::String, BlueprintValue::String("")});
    g.AddVariable({"done", PinType::Bool, BlueprintValue::Bool(false)});

    // start -> branch -> true: set path="true-branch" -> delay(0.5) -> print("after delay") -> done=true
    //                  -> false: print("false path")
    BlueprintNode* start = g.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* branch = g.AddNode(reg.MakeNode("flow.branch"));
    BlueprintNode* getFlag = g.AddNode(reg.MakeNode("var.get"));
    BlueprintNode* setPath = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* constTruePath = g.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* delay = g.AddNode(reg.MakeNode("flow.delay"));
    BlueprintNode* printAfter = g.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* constMsg = g.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* setDone = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* constDone = g.AddNode(reg.MakeNode("const.bool"));
    BlueprintNode* printFalse = g.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* constFalseMsg = g.AddNode(reg.MakeNode("const.string"));

    SetInput(g, getFlag->id, "name", BlueprintValue::String("flag"));
    Link(g, getFlag->id, "value", branch->id, "condition");
    Link(g, start->id, "then", branch->id, "exec");

    SetInput(g, setPath->id, "name", BlueprintValue::String("path"));
    SetInput(g, constTruePath->id, "value", BlueprintValue::String("true-branch"));
    Link(g, constTruePath->id, "value", setPath->id, "value");
    Link(g, branch->id, "true", setPath->id, "exec");

    SetInput(g, delay->id, "duration", BlueprintValue::Float(0.5));
    Link(g, setPath->id, "then", delay->id, "exec");
    Link(g, delay->id, "completed", printAfter->id, "exec");

    SetInput(g, constMsg->id, "value", BlueprintValue::String("after delay"));
    Link(g, constMsg->id, "value", printAfter->id, "message");
    Link(g, printAfter->id, "then", setDone->id, "exec");
    SetInput(g, setDone->id, "name", BlueprintValue::String("done"));
    SetInput(g, constDone->id, "value", BlueprintValue::Bool(true));
    Link(g, constDone->id, "value", setDone->id, "value");

    SetInput(g, constFalseMsg->id, "value", BlueprintValue::String("false path"));
    Link(g, constFalseMsg->id, "value", printFalse->id, "message");
    Link(g, branch->id, "false", printFalse->id, "exec");

    GE_CHECK(g.Validate());

    // ---- run with flag = true ----
    BlueprintVM vm;
    vm.Start(g);
    // Immediately after Start: branch taken, var set, delay scheduled; delayed part not run yet.
    GE_CHECK(vm.IsRunning());
    GE_CHECK(vm.GetVariable("path") == BlueprintValue::String("true-branch"));
    GE_CHECK(vm.GetVariable("done") == BlueprintValue::Bool(false));
    GE_CHECK(vm.PendingDelayCount() == 1);
    GE_CHECK(vm.PrintLog().empty());

    vm.Update(0.25f); // not due yet
    GE_CHECK(vm.PendingDelayCount() == 1);
    GE_CHECK(vm.PrintLog().empty());
    vm.Update(0.25f); // 0.5s total -> delay fires
    GE_CHECK(vm.PendingDelayCount() == 0);
    GE_CHECK_EQ(vm.PrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(vm.PrintLog()[0], std::string("after delay"));
    GE_CHECK(vm.GetVariable("done") == BlueprintValue::Bool(true));

    // ---- run again with flag = false: false branch only, no pending delay ----
    vm.ClearPrintLog();
    vm.ResetVariables(g);
    vm.SetVariable("flag", BlueprintValue::Bool(false));
    // Start() resets variables from graph defaults, so force flag=false via execution context:
    // flip the default in the graph copy instead.
    g.FindVariable("flag")->defaultValue = BlueprintValue::Bool(false);
    vm.Start(g);
    GE_CHECK(vm.PendingDelayCount() == 0);
    GE_CHECK_EQ(vm.PrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(vm.PrintLog()[0], std::string("false path"));
    GE_CHECK(vm.GetVariable("path") == BlueprintValue::String(""));
    GE_CHECK(vm.GetVariable("done") == BlueprintValue::Bool(false));

    // Stop drops pending delays.
    g.FindVariable("flag")->defaultValue = BlueprintValue::Bool(true);
    vm.Start(g);
    GE_CHECK_EQ(vm.PendingDelayCount(), 1);
    vm.Stop();
    GE_CHECK_FALSE(vm.IsRunning());
    GE_CHECK_EQ(vm.PendingDelayCount(), 0);
    vm.Update(1.0f);
    GE_CHECK_EQ(vm.PrintLog().size(), static_cast<size_t>(1));
}

GE_TEST(blueprint, variables_math_logic_and_deprecated_node) {
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    BlueprintGraph g("Math");
    g.AddVariable({"sum", PinType::Float, BlueprintValue::Float(0.0)});
    g.AddVariable({"big", PinType::Bool, BlueprintValue::Bool(false)});
    g.AddVariable({"label", PinType::String, BlueprintValue::String("")});

    BlueprintNode* start = g.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* c2 = g.AddNode(reg.MakeNode("const.float"));
    BlueprintNode* c3 = g.AddNode(reg.MakeNode("const.float"));
    BlueprintNode* add = g.AddNode(reg.MakeNode("math.add"));
    BlueprintNode* setSum = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* mul = g.AddNode(reg.MakeNode("math.mul"));
    BlueprintNode* c10 = g.AddNode(reg.MakeNode("const.float"));
    BlueprintNode* greater = g.AddNode(reg.MakeNode("math.greater"));
    BlueprintNode* setBig = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* constBig = g.AddNode(reg.MakeNode("const.bool"));
    BlueprintNode* notNode = g.AddNode(reg.MakeNode("logic.not"));
    BlueprintNode* setLabel = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* ca = g.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* cb = g.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* concat = g.AddNode(reg.MakeNode("string.concat"));
    // deprecated node type (still works)
    BlueprintNode* legacyLog = g.AddNode(reg.MakeNode("debug.log"));

    SetInput(g, c2->id, "value", BlueprintValue::Float(2.0));
    SetInput(g, c3->id, "value", BlueprintValue::Float(3.0));
    Link(g, c2->id, "value", add->id, "a");
    Link(g, c3->id, "value", add->id, "b");
    SetInput(g, setSum->id, "name", BlueprintValue::String("sum"));
    Link(g, add->id, "result", setSum->id, "value");
    Link(g, start->id, "then", setSum->id, "exec");

    // big = (sum * 10) > 20 => true; label = "a".."b"
    Link(g, add->id, "result", mul->id, "a");
    SetInput(g, c10->id, "value", BlueprintValue::Float(10.0));
    Link(g, c10->id, "value", mul->id, "b");
    Link(g, mul->id, "result", greater->id, "a");
    SetInput(g, greater->id, "b", BlueprintValue::Float(20.0));
    SetInput(g, setBig->id, "name", BlueprintValue::String("big"));
    Link(g, greater->id, "result", setBig->id, "value");
    Link(g, setSum->id, "then", setBig->id, "exec");

    // label = "hello " .. "world"
    SetInput(g, ca->id, "value", BlueprintValue::String("hello "));
    SetInput(g, cb->id, "value", BlueprintValue::String("world"));
    Link(g, ca->id, "value", concat->id, "a");
    Link(g, cb->id, "value", concat->id, "b");
    SetInput(g, setLabel->id, "name", BlueprintValue::String("label"));
    Link(g, concat->id, "result", setLabel->id, "value");
    Link(g, setBig->id, "then", setLabel->id, "exec");
    // not used directly but registered & evaluable
    (void)notNode;
    (void)constBig;

    SetInput(g, legacyLog->id, "message", BlueprintValue::String("legacy log"));
    Link(g, setLabel->id, "then", legacyLog->id, "exec");

    BlueprintVM vm;
    vm.Start(g);
    GE_CHECK(vm.GetVariable("sum").AsFloat() == 5.0);
    GE_CHECK(vm.GetVariable("big").AsBool() == true);
    GE_CHECK(vm.GetVariable("label") == BlueprintValue::String("hello world"));
    GE_CHECK_EQ(vm.PrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(vm.PrintLog()[0], std::string("legacy log"));

    // Missing variable returns a safe default; division by zero warns and returns 0.
    GE_CHECK_FALSE(vm.HasVariable("does_not_exist"));
    GE_CHECK(vm.GetVariable("does_not_exist").AsFloat() == 0.0);
    BlueprintNode* div = g.AddNode(reg.MakeNode("math.div"));
    BlueprintNode* zero = g.AddNode(reg.MakeNode("const.float"));
    SetInput(g, div->id, "a", BlueprintValue::Float(10.0));
    Link(g, zero->id, "value", div->id, "b");
    GE_CHECK(vm.EvaluateOutput(g, div->id, "result").AsFloat() == 0.0);
}

GE_TEST(blueprint, serialization_roundtrip_and_errors) {
    BlueprintGraph g("Serialize");
    g.AddVariable({"hp", PinType::Int, BlueprintValue::Int(100)});
    g.AddVariable({"title", PinType::String, BlueprintValue::String("Hero")});

    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    BlueprintNode* start = g.AddNode(reg.MakeNode("flow.start", 10.0f, 20.0f));
    BlueprintNode* delay = g.AddNode(reg.MakeNode("flow.delay", 200.0f, 20.0f));
    BlueprintNode* print = g.AddNode(reg.MakeNode("debug.print", 400.0f, 20.0f));
    start->id = "node_start";
    delay->id = "node_delay";
    print->id = "node_print";
    SetInput(g, delay->id, "duration", BlueprintValue::Float(0.75));
    SetInput(g, print->id, "message", BlueprintValue::String("done!"));
    Link(g, start->id, "then", delay->id, "exec");
    Link(g, delay->id, "completed", print->id, "exec");

    const std::string text = BlueprintSerializer::SaveToString(g);
    GE_CHECK(text.find("\"format_version\": 1") != std::string::npos);
    GE_CHECK(text.find("\"type\": \"flow.delay\"") != std::string::npos);

    BlueprintGraph loaded;
    ErrorCode err = ErrorCode::Ok;
    GE_CHECK(BlueprintSerializer::LoadFromString(loaded, text, &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::Ok));
    GE_CHECK_EQ(loaded.Name(), std::string("Serialize"));
    GE_CHECK_EQ(loaded.Nodes().size(), g.Nodes().size());
    GE_CHECK_EQ(loaded.Links().size(), g.Links().size());
    GE_CHECK_EQ(loaded.Variables().size(), g.Variables().size());
    GE_CHECK(loaded.Validate());

    const BlueprintNode* loadedDelay = loaded.FindNode("node_delay");
    GE_CHECK_NOT_NULL(loadedDelay);
    GE_CHECK_NEAR(loadedDelay->x, 200.0f, 1e-4f);
    GE_CHECK_NEAR(loadedDelay->FindInput("duration")->value.AsFloat(), 0.75, 1e-6);
    const BlueprintVariable* hp = loaded.FindVariable("hp");
    GE_CHECK_NOT_NULL(hp);
    GE_CHECK(hp->defaultValue == BlueprintValue::Int(100));

    // Loaded graph executes identically.
    BlueprintVM vm;
    vm.Start(loaded);
    GE_CHECK_EQ(vm.PendingDelayCount(), 1);
    vm.Update(0.5f);
    GE_CHECK(vm.PrintLog().empty());
    vm.Update(0.3f);
    GE_CHECK_EQ(vm.PrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(vm.PrintLog()[0], std::string("done!"));

    // File roundtrip.
    const std::string path = fs::JoinPath(paths::BuildTmpDir(), "unit_blueprint/roundtrip.gebp");
    fs::RemoveFile(path);
    GE_CHECK(BlueprintSerializer::SaveToFile(g, path, &err));
    BlueprintGraph fromFile;
    GE_CHECK(BlueprintSerializer::LoadFromFile(fromFile, path, &err));
    GE_CHECK_EQ(fromFile.Nodes().size(), g.Nodes().size());
    fs::RemoveFile(path);

    // ---- error handling ----
    BlueprintGraph bad;
    GE_CHECK_FALSE(BlueprintSerializer::LoadFromString(bad, "{ not json", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BlueprintParseFailed));
    GE_CHECK_FALSE(BlueprintSerializer::LoadFromFile(bad, "missing.gebp", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BlueprintParseFailed));

    // Future format version is rejected explicitly.
    GE_CHECK_FALSE(BlueprintSerializer::LoadFromString(
        bad, "{\"format_version\": 999, \"name\": \"Future\"}", &err));
    GE_CHECK_EQ(ToInt(err), ToInt(ErrorCode::BlueprintFormatVersionUnsupported));

    // Unknown node type is skipped with a warning; valid nodes/links survive.
    const std::string withUnknown =
        "{\"format_version\":1,\"name\":\"U\",\"nodes\":["
        "{\"id\":\"a\",\"type\":\"flow.start\"},"
        "{\"id\":\"b\",\"type\":\"alien.node\"},"
        "{\"id\":\"c\",\"type\":\"debug.print\"}],"
        "\"links\":[{\"from_node\":\"a\",\"from_pin\":\"then\",\"to_node\":\"c\",\"to_pin\":\"exec\"},"
        "{\"from_node\":\"a\",\"from_pin\":\"then\",\"to_node\":\"b\",\"to_pin\":\"exec\"}]}";
    BlueprintGraph partial;
    GE_CHECK(BlueprintSerializer::LoadFromString(partial, withUnknown, &err));
    GE_CHECK_EQ(partial.Nodes().size(), static_cast<size_t>(2));
    GE_CHECK_EQ(partial.Links().size(), static_cast<size_t>(1));
    GE_CHECK_NULL(partial.FindNode("b"));
}
