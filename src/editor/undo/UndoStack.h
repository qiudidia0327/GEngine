#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace ge {

// Command-pattern undo/redo used by scene, blueprint and script edits.
class ICommand {
public:
    virtual ~ICommand() = default;
    virtual void Execute() = 0;
    virtual void Undo() = 0;
    virtual std::string Name() const = 0;
};

class UndoStack {
public:
    explicit UndoStack(size_t maxDepth = 200) : m_maxDepth(maxDepth) {}

    // Executes the command and pushes it onto the undo stack (clears the redo stack).
    void Push(std::unique_ptr<ICommand> command);
    // Records an already-applied command without executing it again.
    void PushExecuted(std::unique_ptr<ICommand> command);

    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }

    bool Undo();
    bool Redo();

    void Clear();
    size_t UndoCount() const { return m_undo.size(); }
    size_t RedoCount() const { return m_redo.size(); }
    std::string UndoName() const { return m_undo.empty() ? std::string() : m_undo.back()->Name(); }
    std::string RedoName() const { return m_redo.empty() ? std::string() : m_redo.back()->Name(); }

private:
    std::vector<std::unique_ptr<ICommand>> m_undo;
    std::vector<std::unique_ptr<ICommand>> m_redo;
    size_t m_maxDepth = 200;
};

} // namespace ge
