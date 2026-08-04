#pragma once

#include <string>

namespace todo
{
    enum class ViewMode { Compact, Detail };

    class ViewController
    {
    public:
        ViewMode mode() const { return mode_; }
        void SetMode(ViewMode mode) { mode_ = mode; }

        // 当前视图的窗口尺寸
        int WindowWidth() const { return mode_ == ViewMode::Compact ? 320 : 900; }
        int WindowHeight() const { return mode_ == ViewMode::Compact ? 440 : 640; }

        // 当前视图对应的页面文件名（导航用）
        const wchar_t* Page() const { return mode_ == ViewMode::Compact ? L"compact.html" : L"detail.html"; }

        // 当前打开的条目 id（详细视图"打开某条"用；简洁视图点击某条会切换）
        const std::string& current_item_id() const { return current_item_id_; }
        void SetCurrentItemId(std::string id) { current_item_id_ = std::move(id); }
        void ClearCurrentItemId() { current_item_id_.clear(); }

    private:
        ViewMode mode_ = ViewMode::Compact;
        std::string current_item_id_;
    };
}