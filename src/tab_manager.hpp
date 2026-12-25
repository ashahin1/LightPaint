#pragma once

#include "pch.hpp"
#include "canvas.hpp"
#include "history.hpp"
#include "image_io.hpp"

struct CanvasTab {
    static constexpr size_t kPerTabHistoryBytes = 128ull * 1024 * 1024; // 128 MB per tab

    Canvas canvas;
    HistoryManager history{ kPerTabHistoryBytes };
    std::wstring filePath;
    std::wstring untitledName = L"Untitled";
    bool canSaveDirectly = false;
    ExportFormat saveFormat = ExportFormat::Png;
    bool sourceFormatIsWebp = false;
    bool isModified = false;
    bool untouchedBlank = true;
    float zoom = 1.0f;
    float panX = 0.0f;
    float panY = 0.0f;
    bool viewInitialized = false;

    std::wstring GetDisplayTitle() const {
        return filePath.empty() ? untitledName : PathUtils::GetFileName(filePath);
    }
};

class TabManager {
public:
    TabManager() = default;
    ~TabManager() = default;

    size_t Count() const { return m_tabs.size(); }
    bool ShouldShowTabBar() const { return m_tabs.size() > 1; }
    int ActiveIndex() const { return m_activeIndex; }

    CanvasTab* GetActive();
    const CanvasTab* GetActive() const;
    CanvasTab* GetTab(int idx);
    const CanvasTab* GetTab(int idx) const;

    std::wstring NextUntitledName();
    int AddTab(std::unique_ptr<CanvasTab> tab);
    int FindTabByPath(const std::wstring& path) const;
    bool SetActiveIndex(int idx);
    int RemoveTab(int idx);
    int NextIndex() const;
    int PrevIndex() const;

    static std::wstring CanonicalizePath(const std::wstring& path);

private:
    std::vector<std::unique_ptr<CanvasTab>> m_tabs;
    int m_activeIndex = -1;
    int m_nextUntitledNum = 1;
};
