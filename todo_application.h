#pragma once

#include "stdafx.h"

#include "core_todo_repository.h"
#include "util_todo_notifier.h"
#include "todo_viewcontroller.h"

namespace todo
{
    using namespace todo::core;
    using namespace todo::util;

    class Application
    {
    public:
        // 推送给 WebView 的 JSON 文本
        using PushFn = std::function<void(const std::string& json_text)>;
        // 视图切换时通知 UI 层（实际调整窗口尺寸并导航）
        using ViewChangeFn = std::function<void(ViewMode mode)>;
        // 展示一条提醒（UI 层负责弹 Toast）
        using ToastFn = std::function<void(const Reminder& reminder)>;

        Application(const nlohmann::json& js):repo_(js){}
        // 非拷贝（持有回调与仓库）
        Application(const Application&) = delete;
        Application& operator=(const Application&) = delete;

        // 注入回调（由 MainWindow 在创建 WebView 后设置）
        void SetPushFn(PushFn fn) { push_ = std::move(fn); }
        void SetViewChangeFn(ViewChangeFn fn) { view_change_ = std::move(fn); }
        void SetToastFn(ToastFn fn) { toast_ = std::move(fn); }

        // 初始化：加载数据文件
        void Initialize();
        // 退出前保存
        void Shutdown();

        // —— 状态访问 ——
        TodoRepository& repo() { return repo_; }
        const ViewController& views() const { return views_; }

        // 处理来自页面的 JSON 消息（见 ARCHITECTURE.md 第 9 节协议）
        void HandleWebMessage(const std::string& msg_json);

        // 每分钟定时器（UI 层 WM_TIMER 调用）
        void OnTimerTick();

        // —— UI 辅助 ——
        // 切换视图模式（会触发 view_change_ 回调）
        void SetViewMode(ViewMode mode);
        // 打开某条（切换到详细视图并定位）
        void OpenItem(const std::string& id);
        // 构造列表数据 JSON（按排序规则 + 过滤）
        nlohmann::json BuildItemsPayload(kFilter filter) const;
        // 构造单条详情 JSON（含 markdown 渲染结果）
        nlohmann::json BuildItemPayload(const std::string& id) const;
        // 构造"当前视图"JSON（{view:"compact"|"detail", item_id:...}）
        nlohmann::json BuildViewPayload() const;

    private:
        // 保存并刷新页面列表（任何数据变更后调用）
        void PersistAndRefresh(kFilter filter);
        // 推送 JSON 对象给页面
        void Push(const nlohmann::json& payload);

        TodoRepository repo_;
        ViewController views_;
        PushFn push_;
        ViewChangeFn view_change_;
        ToastFn toast_;
    };
}