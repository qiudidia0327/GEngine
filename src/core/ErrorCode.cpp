#include "core/ErrorCode.h"

namespace ge {

const char* ErrorCodeName(ErrorCode code) {
    switch (code) {
        case ErrorCode::Ok: return "Ok";
        case ErrorCode::PlatformBase: return "PlatformBase";
        case ErrorCode::WindowInitFailed: return "WindowInitFailed";
        case ErrorCode::GLContextFailed: return "GLContextFailed";
        case ErrorCode::AudioInitFailed: return "AudioInitFailed";
        case ErrorCode::FileOpenFailed: return "FileOpenFailed";
        case ErrorCode::FileReadFailed: return "FileReadFailed";
        case ErrorCode::FileWriteFailed: return "FileWriteFailed";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::HeadlessUnsupported: return "HeadlessUnsupported";
        case ErrorCode::ResourceBase: return "ResourceBase";
        case ErrorCode::ResourceNotFound: return "ResourceNotFound";
        case ErrorCode::ResourceLoadFailed: return "ResourceLoadFailed";
        case ErrorCode::ResourceFormatUnsupported: return "ResourceFormatUnsupported";
        case ErrorCode::ResourceDecodeFailed: return "ResourceDecodeFailed";
        case ErrorCode::ResourceEmpty: return "ResourceEmpty";
        case ErrorCode::SceneBase: return "SceneBase";
        case ErrorCode::SceneFileNotFound: return "SceneFileNotFound";
        case ErrorCode::SceneParseFailed: return "SceneParseFailed";
        case ErrorCode::SceneFormatVersionUnsupported: return "SceneFormatVersionUnsupported";
        case ErrorCode::SceneMigrateFailed: return "SceneMigrateFailed";
        case ErrorCode::SceneSerializeFailed: return "SceneSerializeFailed";
        case ErrorCode::NodeNotFound: return "NodeNotFound";
        case ErrorCode::PrefabNotFound: return "PrefabNotFound";
        case ErrorCode::ScriptBase: return "ScriptBase";
        case ErrorCode::ScriptCompileFailed: return "ScriptCompileFailed";
        case ErrorCode::ScriptRuntimeError: return "ScriptRuntimeError";
        case ErrorCode::ScriptFileNotFound: return "ScriptFileNotFound";
        case ErrorCode::ScriptBindFailed: return "ScriptBindFailed";
        case ErrorCode::BlueprintBase: return "BlueprintBase";
        case ErrorCode::BlueprintParseFailed: return "BlueprintParseFailed";
        case ErrorCode::BlueprintNodeUnknown: return "BlueprintNodeUnknown";
        case ErrorCode::BlueprintLinkInvalid: return "BlueprintLinkInvalid";
        case ErrorCode::BlueprintExecFailed: return "BlueprintExecFailed";
        case ErrorCode::BlueprintFormatVersionUnsupported: return "BlueprintFormatVersionUnsupported";
        case ErrorCode::BlueprintMigrateFailed: return "BlueprintMigrateFailed";
        case ErrorCode::PhysicsBase: return "PhysicsBase";
        case ErrorCode::PhysicsWorldCreateFailed: return "PhysicsWorldCreateFailed";
        case ErrorCode::PhysicsBodyInvalid: return "PhysicsBodyInvalid";
        case ErrorCode::AiBase: return "AiBase";
        case ErrorCode::AiConfigInvalid: return "AiConfigInvalid";
        case ErrorCode::AiNetworkFailed: return "AiNetworkFailed";
        case ErrorCode::AiProviderError: return "AiProviderError";
        case ErrorCode::AiBudgetExceeded: return "AiBudgetExceeded";
        case ErrorCode::AiSensitiveBlocked: return "AiSensitiveBlocked";
        case ErrorCode::AiToolFailed: return "AiToolFailed";
        case ErrorCode::AiBridgeFailed: return "AiBridgeFailed";
        case ErrorCode::BuildBase: return "BuildBase";
        case ErrorCode::BuildConfigInvalid: return "BuildConfigInvalid";
        case ErrorCode::BuildStageFailed: return "BuildStageFailed";
        case ErrorCode::BuildPackageFailed: return "BuildPackageFailed";
        case ErrorCode::Unknown: return "Unknown";
        case ErrorCode::TestFailed: return "TestFailed";
        case ErrorCode::CrashTest: return "CrashTest";
    }
    return "Unrecognized";
}

const char* ErrorCodeSegment(ErrorCode code) {
    const int v = static_cast<int>(code);
    if (v == 0) return "ok";
    switch (v / 1000) {
        case 1: return "platform";
        case 2: return "resource";
        case 3: return "scene";
        case 4: return "script";
        case 5: return "blueprint";
        case 6: return "physics";
        case 7: return "ai";
        case 8: return "build";
        default: return "unknown";
    }
}

} // namespace ge
