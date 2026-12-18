#include "editor/undo/UndoStack.h"

namespace ge {

void UndoStack::Push(std::unique_ptr<ICommand> command) {
    if (!command) return;
    command->Execute();
    PushExecuted(std::move(command));
}

void UndoStack::PushExecuted(std::unique_ptr<ICommand> command) {
    if (!command) return;
    m_redo.clear();
    m_undo.push_back(std::move(command));
    while (m_undo.size() > m_maxDepth && !m_undo.empty()) {
        m_undo.erase(m_undo.begin());
    }
}

bool UndoStack::Undo() {
    if (m_undo.empty()) return false;
    std::unique_ptr<ICommand> cmd = std::move(m_undo.back());
    m_undo.pop_back();
    cmd->Undo();
    m_redo.push_back(std::move(cmd));
    return true;
}

bool UndoStack::Redo() {
    if (m_redo.empty()) return false;
    std::unique_ptr<ICommand> cmd = std::move(m_redo.back());
    m_redo.pop_back();
    cmd->Execute();
    m_undo.push_back(std::move(cmd));
    return true;
}

void UndoStack::Clear() {
    m_undo.clear();
    m_redo.clear();
}

} // namespace ge
