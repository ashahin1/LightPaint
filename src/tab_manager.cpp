#include "tab_manager.hpp"

std::wstring TabManager::CanonicalizePath(const std::wstring& path) {
    if (path.empty()) return L"";
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD len = GetFullPathNameW(path.c_str(), ARRAYSIZE(buf), buf, nullptr);
    if (len > 0 && len < ARRAYSIZE(buf)) {
        return std::wstring(buf, len);
    }
    return path;
}

CanvasTab* TabManager::GetActive() {
    return GetTab(m_activeIndex);
}

const CanvasTab* TabManager::GetActive() const {
    return GetTab(m_activeIndex);
}

CanvasTab* TabManager::GetTab(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.size())) return nullptr;
    return m_tabs[static_cast<size_t>(idx)].get();
}

const CanvasTab* TabManager::GetTab(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.size())) return nullptr;
    return m_tabs[static_cast<size_t>(idx)].get();
}

std::wstring TabManager::NextUntitledName() {
    if (m_nextUntitledNum == 1) {
        ++m_nextUntitledNum;
        return L"Untitled";
    }
    return L"Untitled " + std::to_wstring(m_nextUntitledNum++);
}

int TabManager::AddTab(std::unique_ptr<CanvasTab> tab) {
    if (!tab) return -1;
    m_tabs.push_back(std::move(tab));
    int newIdx = static_cast<int>(m_tabs.size()) - 1;
    if (m_activeIndex < 0) m_activeIndex = newIdx;
    return newIdx;
}

int TabManager::FindTabByPath(const std::wstring& path) const {
    std::wstring canon = CanonicalizePath(path);
    if (canon.empty()) return -1;
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (!m_tabs[i]->filePath.empty()) {
            std::wstring other = CanonicalizePath(m_tabs[i]->filePath);
            if (_wcsicmp(canon.c_str(), other.c_str()) == 0) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

bool TabManager::SetActiveIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.size())) return false;
    m_activeIndex = idx;
    return true;
}

int TabManager::RemoveTab(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.size())) return m_activeIndex;
    m_tabs.erase(m_tabs.begin() + idx);
    if (m_tabs.empty()) {
        m_activeIndex = -1;
    } else if (m_activeIndex > idx) {
        --m_activeIndex;
    } else if (m_activeIndex >= static_cast<int>(m_tabs.size())) {
        m_activeIndex = static_cast<int>(m_tabs.size()) - 1;
    }
    return m_activeIndex;
}

int TabManager::NextIndex() const {
    if (m_tabs.empty()) return -1;
    return (m_activeIndex + 1) % static_cast<int>(m_tabs.size());
}

int TabManager::PrevIndex() const {
    if (m_tabs.empty()) return -1;
    int n = static_cast<int>(m_tabs.size());
    return (m_activeIndex + n - 1) % n;
}
