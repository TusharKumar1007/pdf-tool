#pragma once

#include <optional>
#include <utility>
#include <vector>

namespace pdfstudio {

/**
 * Lightweight bounded undo/redo stack for value snapshots (indices, paths, rotations).
 * Stores zero heavy bitmaps or PDF buffers — instant (<1 ms) undo/redo with minimal RAM.
 */
template <typename State>
class UndoStack {
public:
    explicit UndoStack(size_t maxDepth = 50) : m_maxDepth(maxDepth) {}

    void push(State state) {
        m_redo.clear();
        m_undo.push_back(std::move(state));
        if (m_undo.size() > m_maxDepth) {
            m_undo.erase(m_undo.begin());
        }
    }

    [[nodiscard]] bool canUndo() const noexcept { return !m_undo.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !m_redo.empty(); }

    std::optional<State> undo(State current) {
        if (m_undo.empty()) return std::nullopt;
        m_redo.push_back(std::move(current));
        State prev = std::move(m_undo.back());
        m_undo.pop_back();
        return prev;
    }

    std::optional<State> redo(State current) {
        if (m_redo.empty()) return std::nullopt;
        m_undo.push_back(std::move(current));
        State next = std::move(m_redo.back());
        m_redo.pop_back();
        return next;
    }

    void clear() {
        m_undo.clear();
        m_redo.clear();
    }

private:
    size_t m_maxDepth;
    std::vector<State> m_undo;
    std::vector<State> m_redo;
};

} // namespace pdfstudio
