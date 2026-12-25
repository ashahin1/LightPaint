#pragma once

#include "pch.hpp"
#include "canvas.hpp"

struct HistoryEntry {
    enum class Kind { Patch, Full };
    Kind kind = Kind::Patch;

    // For Patch
    RECT rect = { 0, 0, 0, 0 };

    // For Full
    uint32_t beforeW = 0;
    uint32_t beforeH = 0;
    uint32_t afterW = 0;
    uint32_t afterH = 0;

    std::vector<uint32_t> before;
    std::vector<uint32_t> after;

    uint64_t beforeStateId = 0;
    uint64_t afterStateId = 0;

    size_t MemoryBytes() const {
        return (before.size() + after.size()) * sizeof(uint32_t) + sizeof(HistoryEntry);
    }
};

class HistoryManager {
public:
    static constexpr size_t kDefaultMaxBytes = 256ull * 1024 * 1024; // 256 MB

    explicit HistoryManager(size_t maxBytes = kDefaultMaxBytes);

    void PushPatch(const RECT& rect, std::vector<uint32_t>&& before, std::vector<uint32_t>&& after);
    void PushFull(uint32_t beforeW, uint32_t beforeH, std::vector<uint32_t>&& before,
                  uint32_t afterW, uint32_t afterH, std::vector<uint32_t>&& after);

    bool Undo(Canvas& canvas);
    bool Redo(Canvas& canvas);

    bool CanUndo() const { return !m_undoStack.empty(); }
    bool CanRedo() const { return !m_redoStack.empty(); }
    size_t UndoCount() const { return m_undoStack.size(); }
    size_t RedoCount() const { return m_redoStack.size(); }
    size_t TotalMemoryBytes() const { return m_totalBytes; }
    size_t GetMaxBytes() const { return m_maxBytes; }
    void SetMaxBytes(size_t maxBytes);

    void MarkSaved() { m_savedStateId = m_currentStateId; }
    void MarkUnsaved() { m_savedStateId = UINT64_MAX; }
    bool IsAtSavedState() const { return m_currentStateId == m_savedStateId; }

    void Clear();

private:
    size_t m_maxBytes;
    size_t m_totalBytes = 0;
    uint64_t m_currentStateId = 0;
    uint64_t m_savedStateId = 0;
    uint64_t m_nextStateId = 1;
    std::deque<HistoryEntry> m_undoStack;
    std::deque<HistoryEntry> m_redoStack;

    void ClearRedo();
    void EnforceBudget();
};
