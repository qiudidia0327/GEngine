#include "blueprint/BlueprintNodeRegistry.h"

#include "blueprint/BlueprintLuaInterop.h"
#include "blueprint/BlueprintVM.h"
#include "audio/AudioSystem.h"
#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Input.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Prefab.h"
#include "scene/Scene.h"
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

// The running scene behind the active LuaVM (gameplay blueprint nodes operate on it).
Scene* ActiveBlueprintScene() {
    LuaVM* vm = BlueprintLuaRuntime::Get().ActiveVM();
    return vm != nullptr ? vm->GetScene() : nullptr;
}

Node* FindBlueprintSceneNode(const std::string& nodeName) {
    Scene* scene = ActiveBlueprintScene();
    if (scene == nullptr || nodeName.empty()) return nullptr;
    return scene->FindNodeByName(nodeName);
}

} // namespace

void RegisterBuiltinBlueprintNodes(BlueprintNodeRegistry& reg) {
    // ---- flow ----
    reg.Register(MakeExecDef("flow.start", "flow", "Start", "Entry point of the blueprint event flow.",
                             {}, {Out("then", PinType::Exec)},
                             [](BlueprintExecContext&, BlueprintNode&) {}));

    // Per-frame event entry (fires its "then" pin on every BlueprintVM::Update tick).
    reg.Register(MakeExecDef("flow.update", "flow", "Update (Every Frame)",
                             "Fires every frame; use it for movement, input and timers.",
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

    // ---- extra math (unary + modulo) ----
    auto unaryMath = [&reg](const char* type, const char* title, const char* description,
                            double (*fn)(double)) {
        reg.Register(MakePureDef(type, "math", title, description,
                                 {In("a", PinType::Float, BlueprintValue::Float(0.0))},
                                 {Out("result", PinType::Float)},
                                 [fn](BlueprintExecContext& ctx, BlueprintNode& node,
                                      const std::string&) {
                                     return BlueprintValue::Float(fn(ctx.GetInput(node, "a").AsFloat()));
                                 }));
    };
    unaryMath("math.sin", "Sine", "sin(a) in radians", [](double a) { return std::sin(a); });
    unaryMath("math.cos", "Cosine", "cos(a) in radians", [](double a) { return std::cos(a); });
    unaryMath("math.sqrt", "Square Root", "sqrt(a); returns 0 for negative input",
              [](double a) { return a < 0.0 ? 0.0 : std::sqrt(a); });
    unaryMath("math.abs", "Absolute", "|a|", [](double a) { return std::fabs(a); });
    reg.Register(MakePureDef(
        "math.mod", "math", "Modulo", "Floating point remainder a mod b (0 when b == 0).",
        {In("a", PinType::Float, BlueprintValue::Float(0.0)),
         In("b", PinType::Float, BlueprintValue::Float(1.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            const double b = ctx.GetInput(node, "b").AsFloat();
            if (std::fabs(b) < 1e-12) {
                GE_WARN("blueprint", ErrorCode::InvalidArgument, "math.mod with zero divisor");
                return BlueprintValue::Float(0.0);
            }
            return BlueprintValue::Float(std::fmod(ctx.GetInput(node, "a").AsFloat(), b));
        }));
    reg.Register(MakePureDef(
        "math.clamp", "math", "Clamp", "Clamps value into [min, max].",
        {In("value", PinType::Float, BlueprintValue::Float(0.0)),
         In("min", PinType::Float, BlueprintValue::Float(0.0)),
         In("max", PinType::Float, BlueprintValue::Float(1.0))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            double lo = ctx.GetInput(node, "min").AsFloat();
            double hi = ctx.GetInput(node, "max").AsFloat();
            if (lo > hi) std::swap(lo, hi);
            const double v = ctx.GetInput(node, "value").AsFloat();
            return BlueprintValue::Float(v < lo ? lo : (v > hi ? hi : v));
        }));

    // ---- vec2 helpers (pack / unpack vectors for scene nodes) ----
    reg.Register(MakePureDef(
        "vec2.make", "math", "Make Vec2", "Builds a 2D vector from x and y.",
        {In("x", PinType::Float, BlueprintValue::Float(0.0)),
         In("y", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("value", PinType::Vec2)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Vec2Value(Vec2{
                static_cast<float>(ctx.GetInput(node, "x").AsFloat()),
                static_cast<float>(ctx.GetInput(node, "y").AsFloat())});
        }));
    reg.Register(MakePureDef(
        "vec2.x", "math", "Vec2 X", "X component of a 2D vector.",
        {In("p", PinType::Vec2, BlueprintValue::Vec2Value(Vec2{0.0f, 0.0f}))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Float(ctx.GetInput(node, "p").vec2Value.x);
        }));
    reg.Register(MakePureDef(
        "vec2.y", "math", "Vec2 Y", "Y component of a 2D vector.",
        {In("p", PinType::Vec2, BlueprintValue::Vec2Value(Vec2{0.0f, 0.0f}))},
        {Out("result", PinType::Float)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            return BlueprintValue::Float(ctx.GetInput(node, "p").vec2Value.y);
        }));

    // ---- gameplay helpers: they reach the running scene/input/audio through the active LuaVM ----
    // ---- input ----
    reg.Register(MakePureDef(
        "input.key_down", "input", "Key Down", "Whether a keyboard key is currently held (\"A\", \"Space\", \"Left\"...).",
        {In("key", PinType::String, BlueprintValue::String(""))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            const Key key = Input::KeyFromName(ctx.GetInput(node, "key").AsString());
            return BlueprintValue::Bool(key != Key::Unknown && Input::Get().KeyDown(key));
        }));
    reg.Register(MakePureDef(
        "input.key_pressed", "input", "Key Pressed", "Whether a keyboard key was pressed this frame.",
        {In("key", PinType::String, BlueprintValue::String(""))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            const Key key = Input::KeyFromName(ctx.GetInput(node, "key").AsString());
            return BlueprintValue::Bool(key != Key::Unknown && Input::Get().KeyPressed(key));
        }));
    reg.Register(MakePureDef(
        "input.mouse_down", "input", "Mouse Down", "Whether a mouse button is held (\"left\"/\"right\"/\"middle\").",
        {In("button", PinType::String, BlueprintValue::String("left"))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            const MouseButton button =
                Input::MouseButtonFromName(ctx.GetInput(node, "button").AsString());
            return BlueprintValue::Bool(Input::Get().MouseDown(button));
        }));

    // ---- scene / node gameplay nodes ----
    reg.Register(MakePureDef(
        "scene.get_position", "scene", "Get Node Position", "World position (x, y) of a node found by name.",
        {In("node", PinType::String, BlueprintValue::String(""))},
        {Out("position", PinType::Vec2)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            Node* target = FindBlueprintSceneNode(ctx.GetInput(node, "node").AsString());
            if (target == nullptr) return BlueprintValue::Vec2Value(Vec2{0.0f, 0.0f});
            const Vec3 p = target->WorldPosition();
            return BlueprintValue::Vec2Value(Vec2{p.x, p.y});
        }));
    reg.Register(MakeExecDef(
        "scene.set_position", "scene", "Set Node Position", "Moves a node (found by name) to (x, y).",
        {In("node", PinType::String, BlueprintValue::String("")),
         In("position", PinType::Vec2, BlueprintValue::Vec2Value(Vec2{0.0f, 0.0f}))},
        {Out("then", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const std::string nodeName = ctx.GetInput(node, "node").AsString();
            Node* target = FindBlueprintSceneNode(nodeName);
            if (target == nullptr) {
                GE_WARNF("blueprint", ErrorCode::NodeNotFound,
                         "scene.set_position: node '%s' not found", nodeName.c_str());
            } else {
                const Vec2 p = ctx.GetInput(node, "position").vec2Value;
                Vec3 pos = target->Position();
                pos.x = p.x;
                pos.y = p.y;
                target->SetPosition(pos);
            }
            ctx.Continue(node, "then");
        }));
    reg.Register(MakeExecDef(
        "scene.set_active", "scene", "Set Node Active", "Activates or deactivates a node (found by name).",
        {In("node", PinType::String, BlueprintValue::String("")),
         In("active", PinType::Bool, BlueprintValue::Bool(true))},
        {Out("then", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const std::string nodeName = ctx.GetInput(node, "node").AsString();
            Node* target = FindBlueprintSceneNode(nodeName);
            if (target == nullptr) {
                GE_WARNF("blueprint", ErrorCode::NodeNotFound,
                         "scene.set_active: node '%s' not found", nodeName.c_str());
            } else {
                target->SetActive(ctx.GetInput(node, "active").AsBool());
            }
            ctx.Continue(node, "then");
        }));
    reg.Register(MakeExecDef(
        "scene.translate_node", "scene", "Move Node By",
        "Moves a node (found by name) by an (dx, dy) offset — handy with input.key_down.",
        {In("node", PinType::String, BlueprintValue::String("")),
         In("dx", PinType::Float, BlueprintValue::Float(0.0)),
         In("dy", PinType::Float, BlueprintValue::Float(0.0))},
        {Out("then", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const std::string nodeName = ctx.GetInput(node, "node").AsString();
            Node* target = FindBlueprintSceneNode(nodeName);
            if (target == nullptr) {
                GE_WARNF("blueprint", ErrorCode::NodeNotFound,
                         "scene.translate_node: node '%s' not found", nodeName.c_str());
            } else {
                Vec3 pos = target->Position();
                pos.x += static_cast<float>(ctx.GetInput(node, "dx").AsFloat());
                pos.y += static_cast<float>(ctx.GetInput(node, "dy").AsFloat());
                target->SetPosition(pos);
            }
            ctx.Continue(node, "then");
        }));
    reg.Register(MakePureDef(
        "scene.is_active", "scene", "Is Node Active", "Whether a node (found by name) is active in the hierarchy.",
        {In("node", PinType::String, BlueprintValue::String(""))},
        {Out("result", PinType::Bool)},
        [](BlueprintExecContext& ctx, BlueprintNode& node, const std::string&) {
            Node* target = FindBlueprintSceneNode(ctx.GetInput(node, "node").AsString());
            return BlueprintValue::Bool(target != nullptr && target->IsActiveInHierarchy());
        }));
    reg.Register(MakeExecDef(
        "scene.instantiate", "scene", "Spawn Prefab", "Instantiates a .geprefab into the running scene at (x, y).",
        {In("prefab", PinType::String, BlueprintValue::String("")),
         In("position", PinType::Vec2, BlueprintValue::Vec2Value(Vec2{0.0f, 0.0f}))},
        {Out("then", PinType::Exec), Out("spawned", PinType::String, BlueprintValue::String(""))},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const std::string prefabPath = ctx.GetInput(node, "prefab").AsString();
            std::string spawnedName;
            Scene* scene = ActiveBlueprintScene();
            if (scene == nullptr || scene->Root() == nullptr) {
                GE_WARN("blueprint", ErrorCode::PrefabParseFailed,
                        "scene.instantiate: no active scene");
            } else if (!prefabPath.empty()) {
                ErrorCode err = ErrorCode::Ok;
                Node* spawned = Prefab::Instantiate(*scene, prefabPath, scene->Root(), "", &err);
                if (spawned == nullptr) {
                    GE_WARNF("blueprint", ErrorCode::PrefabParseFailed,
                             "scene.instantiate: failed to spawn '%s' (code %d)", prefabPath.c_str(),
                             ToInt(err));
                } else {
                    const Vec2 p = ctx.GetInput(node, "position").vec2Value;
                    Vec3 pos = spawned->Position();
                    pos.x = p.x;
                    pos.y = p.y;
                    spawned->SetPosition(pos);
                    spawnedName = spawned->Name();
                }
            }
            if (BlueprintPin* pin = node.FindOutput("spawned")) {
                pin->value = BlueprintValue::String(spawnedName);
            }
            ctx.Continue(node, "then");
        }));

    // ---- audio ----
    reg.Register(MakeExecDef(
        "audio.play", "audio", "Play Sound", "Plays an audio asset (.wav/.ogg); the handle can be passed to audio.stop.",
        {In("path", PinType::String, BlueprintValue::String("")),
         In("loop", PinType::Bool, BlueprintValue::Bool(false)),
         In("volume", PinType::Float, BlueprintValue::Float(1.0))},
        {Out("then", PinType::Exec), Out("handle", PinType::Int, BlueprintValue::Int(0))},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            int64_t handle = 0;
            const std::string path = ctx.GetInput(node, "path").AsString();
            AudioSystem& audio = AudioSystem::Get();
            if (!audio.IsInitialized()) {
                GE_WARN("blueprint", ErrorCode::AudioInitFailed,
                        "audio.play: AudioSystem is not initialized");
            } else if (!path.empty()) {
                ResourceHandle<AudioData> clip = ResourceManager::Get().Load<AudioData>(path);
                if (clip.IsValid()) {
                    handle = static_cast<int64_t>(audio.PlayShared(
                        path, *clip.Get(), ctx.GetInput(node, "loop").AsBool(),
                        static_cast<float>(ctx.GetInput(node, "volume").AsFloat())));
                } else {
                    GE_WARNF("blueprint", ErrorCode::ResourceNotFound,
                             "audio.play: could not load '%s'", path.c_str());
                }
            }
            if (BlueprintPin* pin = node.FindOutput("handle")) {
                pin->value = BlueprintValue::Int(handle);
            }
            ctx.Continue(node, "then");
        }));
    reg.Register(MakeExecDef(
        "audio.stop", "audio", "Stop Sound", "Stops a playing sound by handle.",
        {In("handle", PinType::Int, BlueprintValue::Int(0))}, {Out("then", PinType::Exec)},
        [](BlueprintExecContext& ctx, BlueprintNode& node) {
            const int64_t handle = ctx.GetInput(node, "handle").AsInt();
            if (handle > 0) AudioSystem::Get().Stop(static_cast<uint64_t>(handle));
            ctx.Continue(node, "then");
        }));

    // ---- time ----
    reg.Register(MakePureDef("time.elapsed", "time", "Elapsed Time",
                             "Seconds elapsed in the blueprint VM since it started ticking.",
                             {}, {Out("seconds", PinType::Float)},
                             [](BlueprintExecContext& ctx, BlueprintNode&, const std::string&) {
                                 return BlueprintValue::Float(ctx.VM().Time());
                             }));
}

} // namespace ge
