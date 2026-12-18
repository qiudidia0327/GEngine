#include "GE_Test.h"

#include "blueprint/BlueprintGraph.h"
#include "blueprint/BlueprintLuaInterop.h"
#include "blueprint/BlueprintNodeRegistry.h"
#include "blueprint/BlueprintSerializer.h"
#include "blueprint/BlueprintVM.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <string>
#include <vector>

using namespace ge;

namespace {

void SetIn(BlueprintGraph& g, const std::string& nodeId, const std::string& pinName,
           const BlueprintValue& value) {
    BlueprintNode* node = g.FindNode(nodeId);
    GE_CHECK_NOT_NULL(node);
    BlueprintPin* pin = node->FindInput(pinName);
    GE_CHECK_NOT_NULL(pin);
    pin->value = value;
}

void LinkOut(BlueprintGraph& g, const std::string& from, const std::string& fromPin,
             const std::string& to, const std::string& toPin) {
    std::string why;
    const bool ok = g.AddLink({from, fromPin, to, toPin}, &why);
    GE_CHECK_MSG(ok, why.c_str());
}

} // namespace

GE_TEST(blueprint_interop, type_conversion_roundtrip) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    lua_State* L = vm.LuaState();
    GE_CHECK_NOT_NULL(L);
    const int top = lua_gettop(L);

    auto roundtrip = [&](const BlueprintValue& value, PinType preferred = PinType::Any) {
        PushBlueprintValue(L, value);
        const BlueprintValue out = ReadLuaValue(L, -1, preferred);
        lua_pop(L, 1);
        return out;
    };

    // ---- Blueprint -> Lua -> Blueprint roundtrip for every data type ----
    GE_CHECK(roundtrip(BlueprintValue::Bool(true)) == BlueprintValue::Bool(true));
    GE_CHECK(roundtrip(BlueprintValue::Bool(false)) == BlueprintValue::Bool(false));
    GE_CHECK(roundtrip(BlueprintValue::Int(42)) == BlueprintValue::Int(42));
    GE_CHECK(roundtrip(BlueprintValue::Float(2.5)) == BlueprintValue::Float(2.5));
    GE_CHECK(roundtrip(BlueprintValue::String("hello lua")) ==
             BlueprintValue::String("hello lua"));
    const Vec2 v2{1.5f, -2.0f};
    GE_CHECK(roundtrip(BlueprintValue::Vec2Value(v2)) == BlueprintValue::Vec2Value(v2));
    const Vec3 v3{1.0f, 2.0f, 3.5f};
    GE_CHECK(roundtrip(BlueprintValue::Vec3Value(v3)) == BlueprintValue::Vec3Value(v3));

    // Lua pushes values onto the stack with the expected Lua types.
    PushBlueprintValue(L, BlueprintValue::Int(7));
    GE_CHECK(lua_isinteger(L, -1));
    lua_pop(L, 1);
    PushBlueprintValue(L, BlueprintValue::Float(1.25));
    GE_CHECK(lua_isnumber(L, -1));
    GE_CHECK_FALSE(lua_isinteger(L, -1));
    lua_pop(L, 1);
    PushBlueprintValue(L, BlueprintValue::Vec2Value(v2));
    GE_CHECK(lua_istable(L, -1));
    lua_getfield(L, -1, "x");
    GE_CHECK_NEAR(lua_tonumber(L, -1), 1.5, 1e-6);
    lua_pop(L, 2);

    // ---- preferred pin type coercion ----
    GE_CHECK(roundtrip(BlueprintValue::Float(7.0), PinType::Int) == BlueprintValue::Int(7));
    GE_CHECK(roundtrip(BlueprintValue::Int(5), PinType::Float) == BlueprintValue::Float(5.0));
    GE_CHECK(roundtrip(BlueprintValue::Int(1), PinType::Bool) == BlueprintValue::Bool(true));
    GE_CHECK(roundtrip(BlueprintValue::Bool(true), PinType::Int) == BlueprintValue::Int(1));
    GE_CHECK(roundtrip(BlueprintValue::Float(3.0), PinType::String) == BlueprintValue::String("3"));

    // ---- array-style tables {x, y, z} map to Vec2 / Vec3 ----
    lua_newtable(L);
    lua_pushnumber(L, 1.0);
    lua_rawseti(L, -2, 1);
    lua_pushnumber(L, 2.0);
    lua_rawseti(L, -2, 2);
    lua_pushnumber(L, 3.0);
    lua_rawseti(L, -2, 3);
    GE_CHECK(ReadLuaValue(L, -1, PinType::Vec3) == BlueprintValue::Vec3Value({1.0f, 2.0f, 3.0f}));
    GE_CHECK(ReadLuaValue(L, -1, PinType::Vec2) == BlueprintValue::Vec2Value({1.0f, 2.0f}));
    lua_pop(L, 1);

    // ---- named-field table {x=, y=} maps to Vec2 ----
    lua_newtable(L);
    lua_pushnumber(L, 4.0);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, 5.0);
    lua_setfield(L, -2, "y");
    GE_CHECK(ReadLuaValue(L, -1, PinType::Vec2) == BlueprintValue::Vec2Value({4.0f, 5.0f}));
    lua_pop(L, 1);

    // ---- nil and unsupported values degrade safely ----
    lua_pushnil(L);
    GE_CHECK(ReadLuaValue(L, -1, PinType::Any) == BlueprintValue::Float(0.0));
    lua_pop(L, 1);
    GE_CHECK_EQ(lua_gettop(L), top);
    BlueprintLuaRuntime::Get().Shutdown();
    vm.Shutdown();
}

GE_TEST(blueprint_interop, blueprint_calls_lua_with_type_conversion) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_bp_interop_call");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    const std::string scriptPath = fs::JoinPath(dir, "ops.gelua");
    GE_CHECK(fs::WriteTextFile(scriptPath,
                               "local calls = 0\n"
                               "function add3(a, b, c)\n"
                               "  calls = calls + 1\n"
                               "  return a + b + c, 'calls=' .. tostring(calls)\n"
                               "end\n"
                               "function vec_add(v)\n"
                               "  return { x = v.x + 1, y = v.y + 2, z = 3 }\n"
                               "end\n"
                               "function fail_now()\n"
                               "  error('lua boom')\n"
                               "end\n"));

    LuaVM vm;
    GE_CHECK(vm.Initialize());
    BlueprintLuaRuntime::Get().Shutdown();
    BlueprintLuaRuntime::Get().SetActiveVM(&vm);

    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();
    GE_CHECK(reg.Has("lua.call"));
    const BlueprintNodeDef* callDef = reg.Find("lua.call");
    GE_CHECK_NOT_NULL(callDef);
    GE_CHECK_EQ(callDef->category, std::string("script"));
    GE_CHECK_FALSE(callDef->IsPure());
    GE_CHECK(callDef->hasExecInput);
    GE_CHECK_NOT_NULL(callDef->exec);

    BlueprintGraph g("CallLua");
    g.AddVariable({"sum", PinType::Float, BlueprintValue::Float(0.0)});
    g.AddVariable({"vec", PinType::Vec3, BlueprintValue::Vec3Value({0.0f, 0.0f, 0.0f})});
    BlueprintNode* start = g.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* callAdd = g.AddNode(reg.MakeNode("lua.call"));
    BlueprintNode* setSum = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* callVec = g.AddNode(reg.MakeNode("lua.call"));
    BlueprintNode* setVec = g.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* callFail = g.AddNode(reg.MakeNode("lua.call"));
    BlueprintNode* printAfter = g.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* constAfter = g.AddNode(reg.MakeNode("const.string"));

    // start -> CallLua(add3: 1.5, 2.5, 3) -> sum = result (7.0), result2 = "calls=1"
    SetIn(g, callAdd->id, "script", BlueprintValue::String(scriptPath));
    SetIn(g, callAdd->id, "function", BlueprintValue::String("add3"));
    SetIn(g, callAdd->id, "arg1", BlueprintValue::Float(1.5));
    SetIn(g, callAdd->id, "arg2", BlueprintValue::Float(2.5));
    SetIn(g, callAdd->id, "arg3", BlueprintValue::Float(3.0));
    LinkOut(g, start->id, "then", callAdd->id, "exec");
    SetIn(g, setSum->id, "name", BlueprintValue::String("sum"));
    LinkOut(g, callAdd->id, "result", setSum->id, "value");
    LinkOut(g, callAdd->id, "then", setSum->id, "exec");

    // -> CallLua(vec_add: vec2{4,5}) -> Vec3{5,7,3} -> vec variable
    SetIn(g, callVec->id, "script", BlueprintValue::String(scriptPath));
    SetIn(g, callVec->id, "function", BlueprintValue::String("vec_add"));
    SetIn(g, callVec->id, "arg1", BlueprintValue::Vec2Value({4.0f, 5.0f}));
    LinkOut(g, setSum->id, "then", callVec->id, "exec");
    SetIn(g, setVec->id, "name", BlueprintValue::String("vec"));
    LinkOut(g, callVec->id, "result", setVec->id, "value");
    LinkOut(g, callVec->id, "then", setVec->id, "exec");

    // -> CallLua(fail_now) fails in isolation, flow still continues to debug.print
    SetIn(g, callFail->id, "script", BlueprintValue::String(scriptPath));
    SetIn(g, callFail->id, "function", BlueprintValue::String("fail_now"));
    LinkOut(g, setVec->id, "then", callFail->id, "exec");
    SetIn(g, constAfter->id, "value", BlueprintValue::String("after fail"));
    LinkOut(g, constAfter->id, "value", printAfter->id, "message");
    LinkOut(g, callFail->id, "then", printAfter->id, "exec");
    GE_CHECK(g.Validate());

    BlueprintVM bvm;
    bvm.Start(g);
    GE_CHECK_NEAR(bvm.GetVariable("sum").AsFloat(), 7.0, 1e-6);
    const BlueprintNode* addNode = g.FindNode(callAdd->id);
    GE_CHECK(addNode->FindOutput("ok")->value.AsBool());
    GE_CHECK(addNode->FindOutput("result")->value == BlueprintValue::Float(7.0));
    GE_CHECK(addNode->FindOutput("result2")->value == BlueprintValue::String("calls=1"));
    GE_CHECK(bvm.GetVariable("vec") == BlueprintValue::Vec3Value({5.0f, 7.0f, 3.0f}));

    const BlueprintNode* failNode = g.FindNode(callFail->id);
    GE_CHECK_FALSE(failNode->FindOutput("ok")->value.AsBool());
    GE_CHECK(failNode->FindOutput("error")->value.AsString().find("lua boom") !=
             std::string::npos);
    GE_CHECK_EQ(bvm.PrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(bvm.PrintLog()[0], std::string("after fail"));

    // Module environment is cached across calls: the Lua-local counter increments on rerun.
    bvm.Start(g);
    GE_CHECK(g.FindNode(callAdd->id)->FindOutput("result2")->value ==
             BlueprintValue::String("calls=2"));

    // Missing function and missing VM are reported through error pin/outError, never crash.
    std::vector<BlueprintValue> results;
    std::string err;
    GE_CHECK_FALSE(BlueprintLuaRuntime::Get().CallLuaFunction(
        vm, scriptPath, "no_such_function", {}, results, &err));
    GE_CHECK(err.find("not found") != std::string::npos);
    GE_CHECK_FALSE(BlueprintLuaRuntime::Get().CallLuaFunction(
        vm, fs::JoinPath(dir, "missing.gelua"), "add3", {}, results, &err));
    GE_CHECK(err.find("not found") != std::string::npos);

    // Clearing the module cache reloads the script file (counter resets).
    BlueprintLuaRuntime::Get().ClearLuaModuleCache(vm);
    GE_CHECK(BlueprintLuaRuntime::Get().CallLuaFunction(
        vm, scriptPath, "add3", {BlueprintValue::Int(1), BlueprintValue::Int(2),
                                 BlueprintValue::Int(3)},
        results, &err));
    GE_CHECK_EQ(results.size(), static_cast<size_t>(2));
    // Lua 5.4 preserves integer subtype for integer arguments (1 + 2 + 3 -> Int 6).
    GE_CHECK(results[0] == BlueprintValue::Int(6));
    GE_CHECK(results[1] == BlueprintValue::String("calls=1"));

    // No active LuaVM: lua.call reports unavailable and continues.
    BlueprintLuaRuntime::Get().SetActiveVM(nullptr);
    BlueprintGraph noVmGraph("NoVM");
    BlueprintNode* s2 = noVmGraph.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* c2 = noVmGraph.AddNode(reg.MakeNode("lua.call"));
    SetIn(noVmGraph, c2->id, "script", BlueprintValue::String(scriptPath));
    SetIn(noVmGraph, c2->id, "function", BlueprintValue::String("add3"));
    LinkOut(noVmGraph, s2->id, "then", c2->id, "exec");
    BlueprintVM bvm2;
    bvm2.Start(noVmGraph);
    GE_CHECK_FALSE(noVmGraph.FindNode(c2->id)->FindOutput("ok")->value.AsBool());
    GE_CHECK(noVmGraph.FindNode(c2->id)->FindOutput("error")->value.AsString().find(
                 "not available") != std::string::npos);

    BlueprintLuaRuntime::Get().Shutdown();
    vm.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(blueprint_interop, lua_runs_blueprint_with_variables_and_delays) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_bp_interop_run");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    BlueprintNodeRegistry& reg = BlueprintNodeRegistry::Get();

    // ---- branch.gebp: flag (bool override) selects which message is printed ----
    BlueprintGraph branch("BranchBP");
    branch.AddVariable({"flag", PinType::Bool, BlueprintValue::Bool(false)});
    branch.AddVariable({"label", PinType::String, BlueprintValue::String("default")});
    BlueprintNode* start = branch.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* br = branch.AddNode(reg.MakeNode("flow.branch"));
    BlueprintNode* getFlag = branch.AddNode(reg.MakeNode("var.get"));
    BlueprintNode* setTrue = branch.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* trueLabel = branch.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* printTrue = branch.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* trueMsg = branch.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* setFalse = branch.AddNode(reg.MakeNode("var.set"));
    BlueprintNode* falseLabel = branch.AddNode(reg.MakeNode("const.string"));
    BlueprintNode* printFalse = branch.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* falseMsg = branch.AddNode(reg.MakeNode("const.string"));

    SetIn(branch, getFlag->id, "name", BlueprintValue::String("flag"));
    LinkOut(branch, getFlag->id, "value", br->id, "condition");
    LinkOut(branch, start->id, "then", br->id, "exec");

    SetIn(branch, setTrue->id, "name", BlueprintValue::String("label"));
    SetIn(branch, trueLabel->id, "value", BlueprintValue::String("true-path"));
    LinkOut(branch, trueLabel->id, "value", setTrue->id, "value");
    LinkOut(branch, br->id, "true", setTrue->id, "exec");
    SetIn(branch, trueMsg->id, "value", BlueprintValue::String("lua ran true"));
    LinkOut(branch, trueMsg->id, "value", printTrue->id, "message");
    LinkOut(branch, setTrue->id, "then", printTrue->id, "exec");

    SetIn(branch, setFalse->id, "name", BlueprintValue::String("label"));
    SetIn(branch, falseLabel->id, "value", BlueprintValue::String("false-path"));
    LinkOut(branch, falseLabel->id, "value", setFalse->id, "value");
    LinkOut(branch, br->id, "false", setFalse->id, "exec");
    SetIn(branch, falseMsg->id, "value", BlueprintValue::String("lua ran false"));
    LinkOut(branch, falseMsg->id, "value", printFalse->id, "message");
    LinkOut(branch, setFalse->id, "then", printFalse->id, "exec");
    GE_CHECK(branch.Validate());
    const std::string branchPath = fs::JoinPath(dir, "branch.gebp");
    GE_CHECK(BlueprintSerializer::SaveToFile(branch, branchPath));

    // ---- delayed.gebp: start -> delay(0.25) -> print("after delay") ----
    BlueprintGraph delayed("DelayBP");
    BlueprintNode* dStart = delayed.AddNode(reg.MakeNode("flow.start"));
    BlueprintNode* dDelay = delayed.AddNode(reg.MakeNode("flow.delay"));
    BlueprintNode* dPrint = delayed.AddNode(reg.MakeNode("debug.print"));
    BlueprintNode* dMsg = delayed.AddNode(reg.MakeNode("const.string"));
    SetIn(delayed, dDelay->id, "duration", BlueprintValue::Float(0.25));
    LinkOut(delayed, dStart->id, "then", dDelay->id, "exec");
    SetIn(delayed, dMsg->id, "value", BlueprintValue::String("after delay"));
    LinkOut(delayed, dMsg->id, "value", dPrint->id, "message");
    LinkOut(delayed, dDelay->id, "completed", dPrint->id, "exec");
    GE_CHECK(delayed.Validate());
    const std::string delayPath = fs::JoinPath(dir, "delayed.gebp");
    GE_CHECK(BlueprintSerializer::SaveToFile(delayed, delayPath));

    LuaVM vm;
    GE_CHECK(vm.Initialize());
    BlueprintLuaRuntime::Get().Shutdown();
    RegisterBlueprintLuaBindings(vm);
    BlueprintLuaRuntime::Get().ClearPrintLog();

    // API metadata published to LuaApiRegistry (docs / completion / AI single source).
    const LuaApiFunction* api = LuaApiRegistry::Get().Find("ge.run_blueprint");
    GE_CHECK_NOT_NULL(api);
    GE_CHECK_EQ(api->category, std::string("blueprint"));
    GE_CHECK_FALSE(api->deprecated);

    const std::string luaCode =
        "assert(ge.run_blueprint('" + branchPath + "', { flag = true, label = 'ignored' }) == true)\n"
        "assert(ge.run_blueprint('" + branchPath + "', { flag = false }) == true)\n"
        "assert(ge.run_blueprint('" + branchPath + "') == true)\n"
        "assert(ge.run_blueprint('" + delayPath + "') == true)\n"
        "assert(ge.run_blueprint('does/not/exist.gebp') == false)\n"
        "assert(ge.run_blueprint('') == false)\n";
    GE_CHECK_MSG(vm.RunString(luaCode, "=interop"), vm.LastError().c_str());

    const auto& logs = BlueprintLuaRuntime::Get().LastPrintLog();
    GE_CHECK_EQ(logs.size(), static_cast<size_t>(3));
    GE_CHECK_EQ(logs[0], std::string("lua ran true"));
    GE_CHECK_EQ(logs[1], std::string("lua ran false"));
    GE_CHECK_EQ(logs[2], std::string("lua ran false")); // default flag=false
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().ActiveRunCount(), 1); // delayed flow kept alive

    BlueprintLuaRuntime::Get().Tick(0.10f);
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().LastPrintLog().size(), static_cast<size_t>(3));
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().ActiveRunCount(), 1);
    BlueprintLuaRuntime::Get().Tick(0.20f); // 0.30s total -> delay fires and run completes
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().LastPrintLog().size(), static_cast<size_t>(4));
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().LastPrintLog()[3], std::string("after delay"));
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().ActiveRunCount(), 0);

    // Direct runtime call with C++ overrides (no Lua stack involved).
    BlueprintLuaRuntime::Get().ClearPrintLog();
    std::string err;
    GE_CHECK(BlueprintLuaRuntime::Get().RunBlueprint(
        nullptr, branchPath, {{"flag", BlueprintValue::Int(1)}}, &err));
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().LastPrintLog().size(), static_cast<size_t>(1));
    GE_CHECK_EQ(BlueprintLuaRuntime::Get().LastPrintLog()[0], std::string("lua ran true"));

    BlueprintLuaRuntime::Get().Shutdown();
    vm.Shutdown();
    fs::RemoveDirectoryRecursive(dir);
}
