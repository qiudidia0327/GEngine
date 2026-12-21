# GEngine 蓝图节点参考

API version: 1.0

> 由 `scripts/gen_blueprint_docs.py` 从 `BlueprintNodeRegistry` 自动生成。

## audio

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `audio.play` | Play Sound | 否 | True | exec:Exec, path:String, loop:Bool, volume:Float | then:Exec, handle:Int | Plays an audio asset (.wav/.ogg); the handle can be passed to audio.stop. |
| `audio.stop` | Stop Sound | 否 | True | exec:Exec, handle:Int | then:Exec | Stops a playing sound by handle. |

## const

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `const.bool` | Bool | 是 | False | value:Bool | value:Bool | Boolean constant. |
| `const.int` | Int | 是 | False | value:Int | value:Int | Integer constant. |
| `const.float` | Float | 是 | False | value:Float | value:Float | Floating point constant. |
| `const.string` | String | 是 | False | value:String | value:String | String constant. |
| `const.vec2` | Vec2 | 是 | False | value:Vec2 | value:Vec2 | 2D vector constant. |
| `const.vec3` | Vec3 | 是 | False | value:Vec3 | value:Vec3 | 3D vector constant. |

## debug

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `debug.print` | Print | 否 | True | exec:Exec, message:Any | then:Exec | Logs a message to the engine output. |
| `debug.log` (deprecated) | Log (deprecated) | 否 | True | exec:Exec, message:Any | then:Exec | Deprecated alias of debug.print. |

## flow

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `flow.start` | Start | 否 | True | exec:Exec | then:Exec | Entry point of the blueprint event flow. |
| `flow.branch` | Branch | 否 | True | exec:Exec, condition:Bool | true:Exec, false:Exec | Branches the flow depending on a boolean condition. |
| `flow.delay` | Delay | 否 | True | exec:Exec, duration:Float | completed:Exec | Pauses the flow for the given duration (seconds) before continuing. |

## input

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `input.key_down` | Key Down | 是 | False | key:String | result:Bool | Whether a keyboard key is currently held ("A", "Space", "Left"...). |
| `input.key_pressed` | Key Pressed | 是 | False | key:String | result:Bool | Whether a keyboard key was pressed this frame. |
| `input.mouse_down` | Mouse Down | 是 | False | button:String | result:Bool | Whether a mouse button is held ("left"/"right"/"middle"). |

## logic

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `logic.and` | And | 是 | False | a:Bool, b:Bool | result:Bool | a && b |
| `logic.or` | Or | 是 | False | a:Bool, b:Bool | result:Bool | a || b |
| `logic.not` | Not | 是 | False | a:Bool | result:Bool | !a |

## math

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `math.add` | Add | 是 | False | a:Float, b:Float | result:Float | a + b |
| `math.sub` | Subtract | 是 | False | a:Float, b:Float | result:Float | a - b |
| `math.mul` | Multiply | 是 | False | a:Float, b:Float | result:Float | a * b |
| `math.div` | Divide | 是 | False | a:Float, b:Float | result:Float | a / b (returns 0 on division by zero) |
| `math.greater` | Greater | 是 | False | a:Float, b:Float | result:Bool | a > b |
| `math.less` | Less | 是 | False | a:Float, b:Float | result:Bool | a < b |
| `math.equal` | Equal | 是 | False | a:Float, b:Float | result:Bool | a == b |
| `math.sin` | Sine | 是 | False | a:Float | result:Float | sin(a) in radians |
| `math.cos` | Cosine | 是 | False | a:Float | result:Float | cos(a) in radians |
| `math.sqrt` | Square Root | 是 | False | a:Float | result:Float | sqrt(a); returns 0 for negative input |
| `math.abs` | Absolute | 是 | False | a:Float | result:Float | |a| |
| `math.mod` | Modulo | 是 | False | a:Float, b:Float | result:Float | Floating point remainder a mod b (0 when b == 0). |
| `math.clamp` | Clamp | 是 | False | value:Float, min:Float, max:Float | result:Float | Clamps value into [min, max]. |

## scene

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `scene.get_position` | Get Node Position | 是 | False | node:String | position:Vec2 | World position (x, y) of a node found by name. |
| `scene.set_position` | Set Node Position | 否 | True | exec:Exec, node:String, position:Vec2 | then:Exec | Moves a node (found by name) to (x, y). |
| `scene.set_active` | Set Node Active | 否 | True | exec:Exec, node:String, active:Bool | then:Exec | Activates or deactivates a node (found by name). |
| `scene.is_active` | Is Node Active | 是 | False | node:String | result:Bool | Whether a node (found by name) is active in the hierarchy. |
| `scene.instantiate` | Spawn Prefab | 否 | True | exec:Exec, prefab:String, position:Vec2 | then:Exec, spawned:String | Instantiates a .geprefab into the running scene at (x, y). |

## script

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `lua.call` | Call Lua | 否 | True | exec:Exec, script:String, function:String, arg1:Any, arg2:Any, arg3:Any, arg4:Any | then:Exec, ok:Bool, result:Any, result2:Any, error:String | Calls a Lua function from a script file; up to two return values are exposed on result/result2. |

## string

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `string.concat` | Concat | 是 | False | a:String, b:String | result:String | Concatenates two strings. |

## time

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `time.elapsed` | Elapsed Time | 是 | False |  | seconds:Float | Seconds elapsed in the blueprint VM since it started ticking. |

## variable

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `var.set` | Set Variable | 否 | True | exec:Exec, name:String, value:Any | then:Exec | Stores a value into a blueprint variable. |
| `var.get` | Get Variable | 是 | False | name:String | value:Any | Reads a blueprint variable. |
