#pragma once

#include "ai/AiConfig.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace ge {
class Scene;
}

namespace ge::ai {

class EditorFacade;

// Inputs gathered on the main thread before each agent turn (context is always clipped:
// the whole project is never sent, only these summaries).
struct ContextInputs {
    const Scene* scene = nullptr;
    const EditorFacade* facade = nullptr;
    std::string activeScriptPath;
    std::vector<std::string> recentErrors; // empty -> collected from the logger ring buffer
};

struct ContextOptions {
    bool sendContext = true; // master privacy switch ("stop sending context")
    bool includeScene = true;
    bool includeSelection = true;
    bool includeScript = true;
    bool includeErrors = true;
    bool includeLuaApi = true;
    size_t maxChars = 6000;
    size_t maxScriptChars = 2000;
    size_t maxErrors = 8;
    size_t maxSceneNodes = 40;
    size_t maxLuaApis = 40;
    bool includeSystemPrompt = true;
};

// Assembles the system prompt and a clipped context summary: current scene tree, selected
// node, active script, recent error log lines and the Lua API surface.
class ContextBuilder {
public:
    static std::string SystemPrompt();
    // Returns "" when options.sendContext is false.
    static std::string BuildContext(const ContextInputs& inputs, const ContextOptions& options);
    static std::string SystemMessage(const ContextInputs& inputs, const ContextOptions& options);

    static std::vector<std::string> CollectRecentErrors(size_t maxLines);
    static std::string SummarizeScene(const Scene& scene, size_t maxNodes);
};

} // namespace ge::ai
