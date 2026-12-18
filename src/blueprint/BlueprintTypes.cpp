#include "blueprint/BlueprintTypes.h"

#include <cstdio>
#include <cstdlib>

namespace ge {

const char* PinTypeName(PinType type) {
    switch (type) {
        case PinType::Exec: return "Exec";
        case PinType::Bool: return "Bool";
        case PinType::Int: return "Int";
        case PinType::Float: return "Float";
        case PinType::String: return "String";
        case PinType::Vec2: return "Vec2";
        case PinType::Vec3: return "Vec3";
        case PinType::Any: return "Any";
    }
    return "Unknown";
}

PinType PinTypeFromName(const std::string& name) {
    if (name == "Exec") return PinType::Exec;
    if (name == "Bool") return PinType::Bool;
    if (name == "Int") return PinType::Int;
    if (name == "Float") return PinType::Float;
    if (name == "String") return PinType::String;
    if (name == "Vec2") return PinType::Vec2;
    if (name == "Vec3") return PinType::Vec3;
    if (name == "Any") return PinType::Any;
    return PinType::Float;
}

bool ArePinTypesCompatible(PinType outputType, PinType inputType) {
    if (outputType == PinType::Exec || inputType == PinType::Exec) {
        return outputType == PinType::Exec && inputType == PinType::Exec;
    }
    if (outputType == PinType::Any || inputType == PinType::Any) return true;
    if (outputType == inputType) return true;
    // Numeric widening between Int and Float is allowed on data links.
    const bool outNum = outputType == PinType::Int || outputType == PinType::Float;
    const bool inNum = inputType == PinType::Int || inputType == PinType::Float;
    return outNum && inNum;
}

bool BlueprintValue::AsBool() const {
    switch (type) {
        case PinType::Bool: return boolValue;
        case PinType::Int: return intValue != 0;
        case PinType::Float: return floatValue != 0.0;
        case PinType::String: return !stringValue.empty();
        default: return false;
    }
}

int64_t BlueprintValue::AsInt() const {
    switch (type) {
        case PinType::Int: return intValue;
        case PinType::Float: return static_cast<int64_t>(floatValue);
        case PinType::Bool: return boolValue ? 1 : 0;
        default: return 0;
    }
}

double BlueprintValue::AsFloat() const {
    switch (type) {
        case PinType::Float: return floatValue;
        case PinType::Int: return static_cast<double>(intValue);
        case PinType::Bool: return boolValue ? 1.0 : 0.0;
        default: return 0.0;
    }
}

std::string BlueprintValue::AsString() const {
    char buf[96];
    switch (type) {
        case PinType::String: return stringValue;
        case PinType::Bool: return boolValue ? "true" : "false";
        case PinType::Int:
            std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(intValue));
            return buf;
        case PinType::Float:
            std::snprintf(buf, sizeof(buf), "%g", floatValue);
            return buf;
        case PinType::Vec2:
            std::snprintf(buf, sizeof(buf), "(%g, %g)", static_cast<double>(vec2Value.x),
                          static_cast<double>(vec2Value.y));
            return buf;
        case PinType::Vec3:
            std::snprintf(buf, sizeof(buf), "(%g, %g, %g)", static_cast<double>(vec3Value.x),
                          static_cast<double>(vec3Value.y), static_cast<double>(vec3Value.z));
            return buf;
        default: return "";
    }
}

BlueprintValue CoerceValue(const BlueprintValue& value, PinType targetType) {
    if (targetType == PinType::Any || value.type == targetType) return value;
    switch (targetType) {
        case PinType::Bool: return BlueprintValue::Bool(value.AsBool());
        case PinType::Int: return BlueprintValue::Int(value.AsInt());
        case PinType::Float: return BlueprintValue::Float(value.AsFloat());
        case PinType::String: return BlueprintValue::String(value.AsString());
        case PinType::Vec2: return BlueprintValue::Vec2Value(value.vec2Value);
        case PinType::Vec3: return BlueprintValue::Vec3Value(value.vec3Value);
        default: return value;
    }
}

bool BlueprintValue::operator==(const BlueprintValue& o) const {
    if (type != o.type) return false;
    switch (type) {
        case PinType::Bool: return boolValue == o.boolValue;
        case PinType::Int: return intValue == o.intValue;
        case PinType::Float: return floatValue == o.floatValue;
        case PinType::String: return stringValue == o.stringValue;
        case PinType::Vec2: return vec2Value.x == o.vec2Value.x && vec2Value.y == o.vec2Value.y;
        case PinType::Vec3: return vec3Value == o.vec3Value;
        default: return true;
    }
}

} // namespace ge
