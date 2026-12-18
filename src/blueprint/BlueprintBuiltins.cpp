#include "blueprint/BlueprintNodeRegistry.h"

#include "blueprint/BlueprintLuaInterop.h"
#include "blueprint/BlueprintVM.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "scripting/LuaVM.h"

#include <cmath>

namespace ge {

namespace {

BlueprintPinTemplate In(const char* name, PinType type, BlueprintValue def = BlueprintValue()) {
    BlueprintPinTemplate t;
    t.name = name;
    t.type = type;
    if (def.type != type) def = CoerceValue(def, type);
    t.defaultValue = def;
    return t;
}

BlueprintPinTemplate Out(const char* name, PinType type, BlueprintValue def = BlueprintValue()) {
    BlueprintPinTemplate t;
    t.name = name;
    t.type = type;
    t.defaultValue = def;
    return t;
}

BlueprintNodeDef MakeExecDef(const char* type, const char* category, const char* title,
                             const char* description, std::vector<BlueprintPinTemplate> inputs,
                             std::vector<BlueprintPinTemplate> outputs,
                             std::function<void(BlueprintExecContext&, BlueprintNode&)> exec) {
    BlueprintNodeDef def;
    def.type = type;
    def.category = category;
    def.title = title;
    def.description = description;
    def.hasExecInput = true;
    def.inputs = std::move(inputs);
    def.outputs = std::move(outputs);
    def.exec = std::move(exec);
    return def;
}

BlueprintNodeDef MakePureDef(const char* type, const char* category, const char* title,
                             const char* description, std::vector<BlueprintPinTemplate> inputs,
                             std::vector<BlueprintPinTemplate> outputs,
                             std::function<BlueprintValue(BlueprintExecContext&, BlueprintNode&,
                                                          const std::string&)> eval) {
    BlueprintNodeDef def;
    def.type = type;
    def.category = category;
    def.title = title;
    def.description = description;
    def.hasExecInput = false;
    def.inputs = std::move(inputs);
    def.outputs = std::move(outputs);
    def.eval = std::move(eval);
    return def;
}

} // namespace

void RegisterBuiltinBlueprintNodes(BlueprintNodeRegistry& reg) {
    // ---- flow ----
    reg.Register(MakeExecDef("flow.start", "flow", "Start", "Entry point of the blueprint event flow.",
                             {}, {Out("then", PinType::Exec)},
                             [](BlueprintExecContext&, BlueprintNode&) {}));

    reg.Register(MakeExecDef(
        "flow.branch", "flow", "Branch", "Branches the flow depending on a boolean condition.",
        {In("condition", PinType::Bool, BlueprintValue::Bool(false))},
        {Out("true", PinType::Exec), Out("false", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            if (ctx.GetInput(node, "condition").AsBool()) {
                ctx.Continue(node, "true");
            } else {
                ctx.Continue(node, "false");
            }
        }));

    reg.Register(MakeExecDef(
        "flow.delay", "flow", "Delay", "Pauses the flow for the given duration (seconds) before continuing.",
        {In("duration", PinType::Float, BlueprintValue::Float(0.5))}, {Out("completed", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const double seconds = ctx.GetInput(node, "duration").AsFloat();
            if (seconds <= 1e-6) {
                ctx.Continue(node, "completed");
            } else {
                ctx.ScheduleDelay(node, seconds, "completed");
            }
        }));

    // ---- debug ----
    auto printExec = [](BlueprintExecContext& ctx, BlueprintNode& node) {
        ctx.Log(ctx.GetInput(node, "message").AsString());
        ctx.Continue(node, "then");
    };
    reg.Register(MakeExecDef("debug.print", "debug", "Print", "Logs a message to the engine output.",
                             {In("message", PinType::Any, BlueprintValue::String(""))},
                             {Out("then", PinType::Exec)}, printExec));
    {
        BlueprintNodeDef deprecated = MakeExecDef(
            "debug.log", "debug", "Log (deprecated)", "Deprecated alias of debug.print.",
            {In("message", PinType::Any, BlueprintValue::String(""))}, {Out("then", PinType::Exec)},
            [printExec](BlueprintExecContext& ctx, BlueprintNode& node) {
                GE_WARN("blueprint", ErrorCode::Ok,
                        "Blueprint node 'debug.log' is deprecated; use 'debug.print' instead");
                printExec(ctx, node);
            });
        deprecated.deprecated = true;
        deprecated.deprecation = "Use debug.print instead";
        reg.Register(std::move(deprecated));
    }

    // ---- variables ----
    {
        BlueprintNodeDef def;
        def.type = "var.set";
        def.category = "variable";
        def.title = "Set Variable";
        def.description = "Stores a value into a blueprint variable.";
        def.hasExecInput = true;
        def.inputs = {In("name", PinType::String, BlueprintValue::String("")),
                      In("value", PinType::Any, BlueprintValue::Float(0.0))};
        def.outputs = {Out("then", PinType::Exec)};
        def.exec = [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const std::string name = ctx.GetInput(node, "name").AsString();
            if (name.empty()) {
                GE_WARN("blueprint", ErrorCode::InvalidArgument, "var.set with empty variable name");
            } else {
                ctx.SetVariable(name, ctx.GetInput(node, "value"));
            }
            ctx.Continue(node, "then");
        };
        reg.Register(std::move(def));
    }

    reg.Register(MakePureDef("var.get", "variable", "Get Variable", "Reads a blueprint variable.",
                             {In("name", PinType::String, BlueprintValue::String(""))},
                             {Out("value", PinType::Any)},
                             [](BlueprintExecContext& ctx, BlueprintNode& node,
                                const std::string&) { return ctx.GetVariable(ctx.GetInput(node, "name").AsString()); }));

    // ---- constants ----
    // Constant nodes expose an editable input literal "value" and mirror it to the output pin.
    auto constEval = [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
        return ctx.GetInput(node, "value");
    };
    reg.Register(MakePureDef("const.bool", "const", "Bool", "Boolean constant.",
                             {In("value", PinType::Bool, BlueprintValue::Bool(false))},
                             {Out("value", PinType::Bool, BlueprintValue::Bool(false))}, constEval));
    reg.Register(MakePureDef("const.int", "const", "Int", "Integer constant.",
                             {In("value", PinType::Int, BlueprintValue::Int(0))},
                             {Out("value", PinType::Int, BlueprintValue::Int(0))}, constEval));
    reg.Register(MakePureDef("const.float", "const", "Float", "Floating point constant.",
                             {In("value", PinType::Float, BlueprintValue::Float(0.0))},
                             {Out("value", PinType::Float, BlueprintValue::Float(0.0))}, constEval));
    reg.Register(MakePureDef("const.string", "const", "String", "String constant.",
                             {In("value", PinType::String, BlueprintValue::String(""))},
                             {Out("value", PinType::String, BlueprintValue::String(""))}, constEval));

    reg.Register(MakePureDef("const.vec2", "const", "Vec2", "2D vector constant.",
                             {In("value", PinType::Vec2, BlueprintValue::Vec2Value({0.0f, 0.0f}))},
                             {Out("value", PinType::Vec2)}, constEval));
    reg.Register(MakePureDef("const.vec3", "const", "Vec3", "3D vector constant.",
                             {In("value", PinType::Vec3, BlueprintValue::Vec3Value({0.0f, 0.0f, 0.0f}))},
                             {Out("value", PinType::Vec3)}, constEval));

    // ---- math ----
    reg.Register(MakePureDef(
        "math.add", "math", "Add", "a + b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Float(ctx.GetInput(node, "a").AsFloat() +
                                         ctx.GetInput(node, "b").AsFloat());
        }));
    reg.Register(MakePureDef(
        "math.sub", "math", "Subtract", "a - b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Float(ctx.GetInput(node, "a").AsFloat() -
                                         ctx.GetInput(node, "b").AsFloat());
        }));
    reg.Register(MakePureDef(
        "math.mul", "math", "Multiply", "a * b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Float(ctx.GetInput(node, "a").AsFloat() *
                                         ctx.GetInput(node, "b").AsFloat());
        }));
    reg.Register(MakePureDef(
        "math.div", "math", "Divide", "a / b (returns 0 on division by zero)",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(1.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            const double b = ctx.GetInput(node, "b").AsFloat();
            if (std::fabs(b) < 1e-12) {
                GE_WARN("blueprint", ErrorCode::InvalidArgument, "math.div division by zero");
                return BlueprintValue::Float(0.0);
            }
            return BlueprintValue::Float(ctx.GetInput(node, "a").AsFloat() / b);
        }));
    reg.Register(MakePureDef(
        "math.greater", "math", "Greater", "a > b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Bool(ctx.GetInput(node, "a").AsFloat() >
                                        ctx.GetInput(node, "b").AsFloat());
        }));
    reg.Register(MakePureDef(
        "math.less", "math", "Less", "a < b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Bool(ctx.GetInput(node, "a").AsFloat() <
                                        ctx.GetInput(node, "b").AsFloat());
        }));
    reg.Register(MakePureDef(
        "math.equal", "math", "Equal", "a == b",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Bool(std::fabs(ctx.GetInput(node, "a").AsFloat() -
                                                  ctx.GetInput(node, "b").AsFloat()) < 1e-6);
        }));

    // ---- logic ----
    reg.Register(MakePureDef(
        "logic.and", "logic", "And", "a && b",
        {In("a", PinType::Bool, BlueprintValue::Bool(false)),
         In("b", PinType::Bool, BlueprintValue::Bool(false))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Bool(ctx.GetInput(node, "a").AsBool() &&
                                        ctx.GetInput(node, "b").AsBool());
        }));
    reg.Register(MakePureDef("logic.or", "logic", "Or", "a || b",
                             {In("a", PinType::Bool, BlueprintValue::Bool(false)),
                              In("b", PinType::Bool, BlueprintValue::Bool(false))},
                             {Out("result", PinType::Bool)},
                             [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
                                 return BlueprintValue::Bool(ctx.GetInput(node, "a").AsBool() ||
                                                             ctx.GetInput(node, "b").AsBool());
                             }));
    reg.Register(MakePureDef("logic.not", "logic", "Not", "!a",
                             {In("a", PinType::Bool, BlueprintValue::Bool(false))},
                             {Out("result", PinType::Bool)},
                             [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
                                 return BlueprintValue::Bool(!ctx.GetInput(node, "a").AsBool());
                             }));

    // ---- string ----
    reg.Register(MakePureDef("string.concat", "string", "Concat", "Concatenates two strings.",
                             {In("a", PinType::String, BlueprintValue::String("")),
                              In("b", PinType::String, BlueprintValue::String(""))},
                             {Out("result", PinType::String)},
                             [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
                                 return BlueprintValue::String(ctx.GetInput(node, "a").AsString() +
                                                               ctx.GetInput(node, "b").AsString());
                             }));

    // ---- script interop (stage 11): blueprint -> Lua ----
    reg.Register(MakeExecDef(
        "lua.call", "script", "Call Lua",
        "Calls a Lua function from a script file; up to two return values are exposed on result/result2.",
        {In("script", PinType::String, BlueprintValue::String("")),
         In("function", PinType::String, BlueprintValue::String("")),
         In("arg1", PinType::Any), In("arg2", PinType::Any), In("arg3", PinType::Any),
         In("arg4", PinType::Any)},
        {Out("then", PinType::Exec), Out("ok", PinType::Bool, BlueprintValue::Bool(false)),
         Out("result", PinType::Any), Out("result2", PinType::Any),
         Out("error", PinType::String, BlueprintValue::String(""))},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            auto setOutput = [&node](const char* pinName, const BlueprintValue& value) {
                if (BlueprintPin* pin = node.FindOutput(pinName)) pin->value = value;
            };
            const std::string script = ctx.GetInput(node, "script").AsString();
            const std::string function = ctx.GetInput(node, "function").AsString();
            std::vector<BlueprintValue> args;
            args.reserve(4);
            args.push_back(ctx.GetInput(node, "arg1"));
            args.push_back(ctx.GetInput(node, "arg2"));
            args.push_back(ctx.GetInput(node, "arg3"));
            args.push_back(ctx.GetInput(node, "arg4"));

            bool ok = false;
            std::string error;
            std::vector<BlueprintValue> results;
            LuaVM* vm = BlueprintLuaRuntime::Get().ActiveVM();
            if (vm == nullptr || !vm->IsInitialized()) {
                error = "lua.call: LuaVM is not available";
                GE_WARN("interop", ErrorCode::ScriptRuntimeError, error.c_str());
            } else {
                ok = BlueprintLuaRuntime::Get().CallLuaFunction(*vm, script, function, args,
                                                                results, &error);
            }
            setOutput("ok", BlueprintValue::Bool(ok));
            setOutput("result", results.size() > 0 ? results[0] : BlueprintValue::Float(0.0));
            setOutput("result2", results.size() > 1 ? results[1] : BlueprintValue::Float(0.0));
            setOutput("error", BlueprintValue::String(ok ? std::string() : error));
            ctx.Continue(node, "then");
        }));
}

} // namespace ge
