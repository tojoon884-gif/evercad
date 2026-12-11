#pragma once

#include "core/Document.h"

#include <vector>

// Snapshot-based undo/redo. Simple and robust: a tool calls record(doc)
// immediately BEFORE it mutates the document, and undo restores the snapshot.
// If models get big, swap this for a command log without touching the tools'
// call sites (they only ever call record()).
class History {
public:
    void record(const Document& before) {
        m_undo.push_back(before);
        m_undoIds.push_back(m_cur);
        if (m_undo.size() > kMaxDepth) {
            m_undo.erase(m_undo.begin());
            m_undoIds.erase(m_undoIds.begin());
        }
        m_redo.clear();
        m_redoIds.clear();
        m_cur = m_next++;
    }

    bool undo(Document& current) {
        if (m_undo.empty()) return false;
        m_redo.push_back(std::move(current));
        m_redoIds.push_back(m_cur);
        current = std::move(m_undo.back());
        m_cur = m_undoIds.back();
        m_undo.pop_back();
        m_undoIds.pop_back();
        return true;
    }

    bool redo(Document& current) {
        if (m_redo.empty()) return false;
        m_undo.push_back(std::move(current));
        m_undoIds.push_back(m_cur);
        current = std::move(m_redo.back());
        m_cur = m_redoIds.back();
        m_redo.pop_back();
        m_redoIds.pop_back();
        return true;
    }

    void clear() {
        m_undo.clear();
        m_redo.clear();
        m_undoIds.clear();
        m_redoIds.clear();
        m_cur = m_next++;  // a different document now
    }

    // Identifies the current state of the document: changes with every recorded edit, and returns to an earlier
    // value when undo/redo returns to that state. The application compares it with the value at the last save.
    unsigned long long stateId() const { return m_cur; }

    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }

private:
    static constexpr size_t kMaxDepth = 100;
    std::vector<Document> m_undo, m_redo;
    std::vector<unsigned long long> m_undoIds, m_redoIds;
    unsigned long long m_cur = 1, m_next = 2;
};
