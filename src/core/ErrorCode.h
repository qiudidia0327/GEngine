#pragma once

namespace ge {

// Unified segmented error codes.
// 0      : success
// 1xxx   : platform / window / IO
// 2xxx   : resource
// 3xxx   : scene / serialization
// 4xxx   : scripting (Lua)
// 5xxx   : blueprint
// 6xxx   : physics
// 7xxx   : AI / network
// 8xxx   : build / packaging
// 9xxx   : unknown / test
enum class ErrorCode : int {
    Ok = 0,

    // ---- 1xxx platform ----
    PlatformBase = 1000,
    WindowInitFailed = 1001,
    GLContextFailed = 1002,
    AudioInitFailed = 1003,
    FileOpenFailed = 1004,
    FileReadFailed = 1005,
    FileWriteFailed = 1006,
    InvalidArgument = 1007,
    HeadlessUnsupported = 1008,

    // ---- 2xxx resource ----
    ResourceBase = 2000,
    ResourceNotFound = 2001,
    ResourceLoadFailed = 2002,
    ResourceFormatUnsupported = 2003,
    ResourceDecodeFailed = 2004,
    ResourceEmpty = 2005,
    ShaderParseFailed = 2010,
    MaterialParseFailed = 2011,
    ShaderCompileFailed = 2012,

    // ---- 3xxx scene / serialization ----
    SceneBase = 3000,
    SceneFileNotFound = 3001,
    SceneParseFailed = 3002,
    SceneFormatVersionUnsupported = 3003,
    SceneMigrateFailed = 3004,
    SceneSerializeFailed = 3005,
    NodeNotFound = 3006,
    PrefabNotFound = 3007,
    PrefabParseFailed = 3008,
    PrefabFormatVersionUnsupported = 3009,

    // ---- 4xxx scripting ----
    ScriptBase = 4000,
    ScriptCompileFailed = 4001,
    ScriptRuntimeError = 4002,
    ScriptFileNotFound = 4003,
    ScriptBindFailed = 4004,

    // ---- 5xxx blueprint ----
    BlueprintBase = 5000,
    BlueprintParseFailed = 5001,
    BlueprintNodeUnknown = 5002,
    BlueprintLinkInvalid = 5003,
    BlueprintExecFailed = 5004,
    BlueprintFormatVersionUnsupported = 5005,
    BlueprintMigrateFailed = 5006,

    // ---- 6xxx physics ----
    PhysicsBase = 6000,
    PhysicsWorldCreateFailed = 6001,
    PhysicsBodyInvalid = 6002,

    // ---- 7xxx AI / network ----
    AiBase = 7000,
    AiConfigInvalid = 7001,
    AiNetworkFailed = 7002,
    AiProviderError = 7003,
    AiBudgetExceeded = 7004,
    AiSensitiveBlocked = 7005,
    AiToolFailed = 7006,
    AiBridgeFailed = 7007,

    // ---- 8xxx build / packaging ----
    BuildBase = 8000,
    BuildConfigInvalid = 8001,
    BuildStageFailed = 8002,
    BuildPackageFailed = 8003,

    // ---- 9xxx unknown / test ----
    Unknown = 9000,
    TestFailed = 9001,
    CrashTest = 9002,
};

inline constexpr int ToInt(ErrorCode c) { return static_cast<int>(c); }

// Short symbolic name, e.g. "WindowInitFailed".
const char* ErrorCodeName(ErrorCode code);

// Segment name, e.g. "platform", "resource", ...
const char* ErrorCodeSegment(ErrorCode code);

inline constexpr bool IsOk(ErrorCode c) { return c == ErrorCode::Ok; }
inline constexpr bool IsError(ErrorCode c) { return c != ErrorCode::Ok; }

} // namespace ge
