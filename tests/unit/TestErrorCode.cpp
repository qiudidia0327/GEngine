#include "GE_Test.h"

#include "core/ErrorCode.h"

#include <cstring>

using namespace ge;

GE_TEST(errorcode, segments_and_names) {
    GE_CHECK_EQ(ToInt(ErrorCode::Ok), 0);
    GE_CHECK(IsOk(ErrorCode::Ok));
    GE_CHECK(IsError(ErrorCode::WindowInitFailed));

    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::Ok), "ok") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::WindowInitFailed), "platform") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::ResourceNotFound), "resource") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::SceneParseFailed), "scene") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::ScriptCompileFailed), "script") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::BlueprintParseFailed), "blueprint") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::PhysicsBodyInvalid), "physics") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::AiNetworkFailed), "ai") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::BuildPackageFailed), "build") == 0);
    GE_CHECK(std::strcmp(ErrorCodeSegment(ErrorCode::Unknown), "unknown") == 0);

    GE_CHECK(std::strcmp(ErrorCodeName(ErrorCode::WindowInitFailed), "WindowInitFailed") == 0);
    GE_CHECK(std::strcmp(ErrorCodeName(ErrorCode::AiBudgetExceeded), "AiBudgetExceeded") == 0);
    GE_CHECK(std::strcmp(ErrorCodeName(ErrorCode::Ok), "Ok") == 0);

    // Every enum value in a segment maps to a meaningful name.
    GE_CHECK(std::strcmp(ErrorCodeName(static_cast<ErrorCode>(123456)), "Unrecognized") == 0);
}
