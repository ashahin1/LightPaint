#include "history.hpp"

HistoryManager::HistoryManager(size_t maxBytes) : m_maxBytes(maxBytes) {}

void HistoryManager::ClearRedo() {
    for (const auto& e : m_redoStack) {
        size_t b = e.MemoryBytes();
        m_totalBytes = (b <= m_totalBytes) ? (m_totalBytes - b) : 0;
    }
    m_redoStack.clear();
}

void HistoryManager::EnforceBudget() {
    while (m_totalBytes > m_maxBytes && m_undoStack.size() > 1) {
        size_t b = m_undoStack.front().MemoryBytes();
        m_totalBytes = (b <= m_totalBytes) ? (m_totalBytes - b) : 0;
        m_undoStack.pop_front();
    }
}

void HistoryManager::SetMaxBytes(size_t maxBytes) {
    m_maxBytes = std::max<size_t>(maxBytes, 16ull * 1024 * 1024);
    EnforceBudget();
}

void HistoryManager::PushPatch(const RECT& rect, std::vector<uint32_t>&& before, std::vector<uint32_t>&& after) {
    if (rect.left >= rect.right || rect.top >= rect.bottom) return;
    if (before.empty() || before.size() != after.size()) return;
    if (before == after) return;

    ClearRedo();

    HistoryEntry entry;
    entry.kind = HistoryEntry::Kind::Patch;
    entry.rect = rect;
    entry.before = std::move(before);
    entry.after = std::move(after);
    entry.beforeStateId = m_currentStateId;
    entry.afterStateId = m_nextStateId++;
    m_currentStateId = entry.afterStateId;
    m_totalBytes += entry.MemoryBytes();
    m_undoStack.push_back(std::move(entry));
    EnforceBudget();
}

void HistoryManager::PushFull(uint32_t beforeW, uint32_t beforeH, std::vector<uint32_t>&& before,
                              uint32_t afterW, uint32_t afterH, std::vector<uint32_t>&& after) {
    if (before.empty() || after.empty()) return;

    ClearRedo();

    HistoryEntry entry;
    entry.kind = HistoryEntry::Kind::Full;
    entry.beforeW = beforeW;
    entry.beforeH = beforeH;
    entry.afterW = afterW;
    entry.afterH = afterH;
    entry.before = std::move(before);
    entry.after = std::move(after);
    entry.beforeStateId = m_currentStateId;
    entry.afterStateId = m_nextStateId++;
    m_currentStateId = entry.afterStateId;
    m_totalBytes += entry.MemoryBytes();
    m_undoStack.push_back(std::move(entry));
    EnforceBudget();
}

bool HistoryManager::Undo(Canvas& canvas) {
    if (m_undoStack.empty()) return false;
    HistoryEntry entry = std::move(m_undoStack.back());
    m_undoStack.pop_back();

    if (entry.kind == HistoryEntry::Kind::Patch) {
        canvas.WriteRegionRaw(entry.rect, entry.before);
    } else {
        canvas.SetPixels(entry.beforeW, entry.beforeH, entry.before);
    }

    m_currentStateId = entry.beforeStateId;
    m_redoStack.push_back(std::move(entry));
    return true;
}

bool HistoryManager::Redo(Canvas& canvas) {
    if (m_redoStack.empty()) return false;
    HistoryEntry entry = std::move(m_redoStack.back());
    m_redoStack.pop_back();

    if (entry.kind == HistoryEntry::Kind::Patch) {
        canvas.WriteRegionRaw(entry.rect, entry.after);
    } else {
        canvas.SetPixels(entry.afterW, entry.afterH, entry.after);
    }

    m_currentStateId = entry.afterStateId;
    m_undoStack.push_back(std::move(entry));
    return true;
}

void HistoryManager::Clear() {
    m_undoStack.clear();
    m_redoStack.clear();
    m_totalBytes = 0;
    m_currentStateId = 0;
    m_savedStateId = 0;
    m_nextStateId = 1;
}
