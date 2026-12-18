#pragma once

#include "math/Math.h"

#include <cstdint>
#include <string>

namespace ge {

// Pin data types in the visual scripting graph.
enum class PinType : int {
    Exec = 0,
    Bool = 1,
    Int = 2,
    Float = 3,
    String = 4,
    Vec2 = 5,
    Vec3 = 6,
    Any = 7, // dynamically typed (variables)
};

const char* PinTypeName(PinType type);
PinType PinTypeFromName(const std::string& name);
bool ArePinTypesCompatible(PinType outputType, PinType inputType);

// Dynamic blueprint value carried on data pins / variables.
struct BlueprintValue {
    PinType type = PinType::Float;
    bool boolValue = false;
    int64_t intValue = 0;
    double floatValue = 0.0;
    std::string stringValue;
    Vec2 vec2Value{};
    Vec3 vec3Value{};

    static BlueprintValue Bool(bool v) {
        BlueprintValue r;
        r.type = PinType::Bool;
        r.boolValue = v;
        return r;
    }
    static BlueprintValue Int(int64_t v) {
        BlueprintValue r;
        r.type = PinType::Int;
        r.intValue = v;
        return r;
    }
    static BlueprintValue Float(double v) {
        BlueprintValue r;
        r.type = PinType::Float;
        r.floatValue = v;
        return r;
    }
    static BlueprintValue String(std::string v) {
        BlueprintValue r;
        r.type = PinType::String;
        r.stringValue = std::move(v);
        return r;
    }
    static BlueprintValue Vec2Value(const Vec2& v) {
        BlueprintValue r;
        r.type = PinType::Vec2;
        r.vec2Value = v;
        return r;
    }
    static BlueprintValue Vec3Value(const Vec3& v) {
        BlueprintValue r;
        r.type = PinType::Vec3;
        r.vec3Value = v;
        return r;
    }

    bool AsBool() const;
    int64_t AsInt() const;
    double AsFloat() const;
    std::string AsString() const;

    bool operator==(const BlueprintValue& other) const;
    bool operator!=(const BlueprintValue& other) const { return !(*this == other); }
};

// Converts a value to the given concrete pin type (Any keeps the value unchanged).
BlueprintValue CoerceValue(const BlueprintValue& value, PinType targetType);

} // namespace ge
