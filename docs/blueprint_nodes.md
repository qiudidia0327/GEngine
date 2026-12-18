# GEngine 蓝图节点参考

API version: 1.0

> 由 `scripts/gen_blueprint_docs.py` 从 `BlueprintNodeRegistry` 自动生成。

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

## script

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `lua.call` | Call Lua | 否 | True | exec:Exec, script:String, function:String, arg1:Any, arg2:Any, arg3:Any, arg4:Any | then:Exec, ok:Bool, result:Any, result2:Any, error:String | Calls a Lua function from a script file; up to two return values are exposed on result/result2. |

## string

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `string.concat` | Concat | 是 | False | a:String, b:String | result:String | Concatenates two strings. |

## variable

| 类型 | 标题 | 纯函数 | Exec 输入 | 输入引脚 | 输出引脚 | 说明 |
|---|---|---|---|---|---|---|
| `var.set` | Set Variable | 否 | True | exec:Exec, name:String, value:Any | then:Exec | Stores a value into a blueprint variable. |
| `var.get` | Get Variable | 是 | False | name:String | value:Any | Reads a blueprint variable. |
