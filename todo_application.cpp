#include "stdafx.h"
#include "todo_application.h"

#include <shellapi.h>  // ShellExecuteW（预览外部链接）

#include "util_todo_autostart.h"
#include "util_todo_markdown.h"

namespace todo
{
    void Application::Initialize()
    {
        try
        {
            repo_.load();
        } catch (const std::exception& e)
        {
            // 数据文件损坏：继续以空数据运行（UI 仍可用），避免应用无法启动
            OutputDebugStringA(( "Todo: data load failed: " +
                std::string(e.what()) + "\n" ).c_str());
        }
        // 每日任务排程兜底：示例数据/旧版本升级/手动编辑的数据中
        // next_remind_at 可能为 0（表示未初始化），这里统一补算
        const int64_t now = GetSeconds();
        bool changed = false;
        for (const auto& item : repo_.getItems())
        {
            if (item.repeat_type == "daily" && item.next_remind_at == 0)
            {
                TodoItem t = item;
                t.next_remind_at = NextDailyRemind(t.repeat_times, now);
                repo_.update(t);
                changed = true;
            }
        }
        if (changed) repo_.save();
    }

    void Application::Shutdown()
    {
        repo_.save();
    }

    void Application::Push(const nlohmann::json& payload)
    {
        if (push_) push_(payload.dump());
    }

    nlohmann::json Application::BuildViewPayload() const
    {
        nlohmann::json p;
        p["type"] = "view";
        p["view"] = views_.mode() == ViewMode::Compact ? "compact" : "detail";
        p["item_id"] = views_.current_item_id();
        return p;
    }

    nlohmann::json Application::BuildItemsPayload(kFilter filter) const
    {
        const int64_t now = GetSeconds();
        nlohmann::json items = nlohmann::json::array();
        for (const auto& item : repo_.query(filter, now))
        {
            nlohmann::json j = ToJson(item);
            j["priority"] = CombinedPriority(item, now);          // 综合优先级（排序依据）
            j["overdue"] = IsOverdueUnacked(item, now);           // 过期未确认 → 标红
            j["due_text"] = "";  // 预留：时间显示由前端用 due_at 本地化
            items.push_back(std::move(j));
        }
        nlohmann::json p;
        p["type"] = "items";
        p["items"] = std::move(items);
        // filter 用协议值（"active"/"completed"/...），前端用它与 currentFilter 比较；
        // 若返回中文显示名（FilterName），比较永远不相等 → 前端反复发 list → 无限消息循环卡死
        switch (filter)
        {
            case kFilter::Completed: p["filter"] = "completed"; break;
            case kFilter::Overdue:   p["filter"] = "overdue";   break;
            case kFilter::All:       p["filter"] = "all";       break;
            default:                 p["filter"] = "active";    break;
        }
        return p;
    }

    nlohmann::json Application::BuildItemPayload(const std::string& id) const
    {
        nlohmann::json p;
        p["type"] = "openItem";
        auto item = repo_.find(id);
        if (!item)
        {
            p["item"] = nullptr;
            return p;
        }
        const int64_t now = GetSeconds();
        nlohmann::json j = ToJson(*item);
        j["priority"] = CombinedPriority(*item, now);
        j["overdue"] = IsOverdueUnacked(*item, now);
        j["html"] = MarkdownToHtml(item->content);  // 预览用渲染结果
        p["item"] = std::move(j);
        return p;
    }

    void Application::PersistAndRefresh(kFilter filter)
    {
        repo_.save();  // 立即落盘，防崩溃丢数据
        Push(BuildItemsPayload(filter));
    }

    void Application::SetViewMode(ViewMode mode)
    {
        if (views_.mode() == mode) return;
        views_.SetMode(mode);
        if (view_change_) view_change_(mode);  // UI 层调整窗口并导航
    }

    void Application::OpenItem(const std::string& id)
    {
        views_.SetCurrentItemId(id);
        if (views_.mode() == ViewMode::Detail)
        {
            // 已在详细视图：不重复导航，直接推送新条目详情
            // （否则点击其他项目时表单不会更新）
            Push(BuildItemPayload(id));
        }
        else
        {
            SetViewMode(ViewMode::Detail);
            // 页面加载完成后由 init 流程推 openItem（见 HandleWebMessage 的 init 分支）
        }
    }

    void Application::HandleWebMessage(const std::string& msg_json)
    {
        nlohmann::json msg;
        try
        {
            msg = nlohmann::json::parse(msg_json);
        } catch (const std::exception&)
        {
            return;  // 非法消息，忽略
        }
        if (!msg.is_object() || !msg.contains("type") || !msg["type"].is_string())
            return;
        const std::string type = msg["type"].get<std::string>();

        if (type == "openExternal")
        {
            // 预览链接：用系统默认浏览器打开（不允许在 WebView 内跳转）
            const std::string url = msg.value("url", "");
            if (!url.empty())
            {
                std::wstring wurl = todo::core::Utf8ToWchar(url);
                ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return;
        }

        if (type == "init")
        {
            // 页面加载完成：先推视图状态，再推列表；若处于详细视图且有目标条目则推详情
            Push(BuildViewPayload());
            Push(BuildItemsPayload(kFilter::Active));
            const std::string& id = views_.current_item_id();
            if (views_.mode() == ViewMode::Detail && !id.empty())
            {
                Push(BuildItemPayload(id));
            }
            return;
        }

        if (type == "saveItem")
        {
            if (!msg.contains("item") || !msg["item"].is_object()) return;
            TodoItem t = FromJson(msg["item"]);
            const int64_t now = GetSeconds();
            if (t.id.empty())
            {
                // 新建：生成 id、创建时间；每日任务初始化下一次提醒时刻
                if (t.repeat_type == "daily" && t.next_remind_at == 0)
                    t.next_remind_at = NextDailyRemind(t.repeat_times, now);
                repo_.add(t);
            }
            else
            {
                // 更新：保留服务端维护的字段（创建时间、通知标记）
                if (auto existing = repo_.find(t.id))
                {
                    t.created_at = existing->created_at;
                    t.notified_1d = existing->notified_1d;
                    t.notified_1h = existing->notified_1h;
                    // 重复排程维护：类型/时刻变化才重排；未变化保留原排程（不打断已排好的提醒）
                    if (t.repeat_type == "daily")
                    {
                        if (existing->repeat_type != "daily" || existing->repeat_times != t.repeat_times)
                            t.next_remind_at = NextDailyRemind(t.repeat_times, now);
                        else
                            t.next_remind_at = existing->next_remind_at;
                    }
                    else
                    {
                        t.next_remind_at = 0;  // 非每日类型无排程
                    }
                }
                repo_.update(t);
            }
            PersistAndRefresh(kFilter::Active);
            return;
        }

        if (type == "deleteItem")
        {
            const std::string id = msg.value("id", "");
            if (!id.empty()) repo_.remove(id);
            PersistAndRefresh(kFilter::Active);
            return;
        }

        if (type == "toggleComplete")
        {
            const std::string id = msg.value("id", "");
            if (auto item = repo_.find(id))
            {
                item->completed = !item->completed;
                // 用户点击确认按钮代表已知晓该事项（含过期状态），
                // 过期条目无需再单独点"确认过期"
                if (IsOverdue(*item, GetSeconds()))
                {
                    item->overdue_ack = true;
                }
                repo_.update(*item);
                PersistAndRefresh(kFilter::Active);
            }
            return;
        }

        if (type == "ackOverdue")
        {
            const std::string id = msg.value("id", "");
            if (auto item = repo_.find(id))
            {
                item->overdue_ack = true;  // 确认后取消置顶并从默认列表隐藏
                repo_.update(*item);
                PersistAndRefresh(kFilter::Active);
            }
            return;
        }

        if (type == "openItem")
        {
            OpenItem(msg.value("id", ""));
            return;
        }

        if (type == "renderMd")
        {
            // 预览：渲染 markdown 源码为 HTML（内容不落盘）
            nlohmann::json p;
            p["type"] = "renderMd";
            p["html"] = MarkdownToHtml(msg.value("content", ""));
            Push(p);
            return;
        }

        if (type == "list")
        {
            // 按过滤模式重新拉取列表（详细视图左侧 tab 切换）
            const std::string f = msg.value("filter", "active");
            kFilter filter = kFilter::Active;
            if (f == "completed") filter = kFilter::Completed;
            else if (f == "overdue") filter = kFilter::Overdue;
            else if (f == "all") filter = kFilter::All;
            Push(BuildItemsPayload(filter));
            return;
        }

        if (type == "switchView")
        {
            const std::string view = msg.value("view", "");
            SetViewMode(view == "detail" ? ViewMode::Detail : ViewMode::Compact);
            return;
        }

        if (type == "setAutostart")
        {
            SetAutostart(msg.value("enabled", false));
            return;
        }
    }

    void Application::OnTimerTick()
    {
        const int64_t now = GetSeconds();
        for (const auto& r : CheckReminders(repo_, now))
        {
            if (toast_) toast_(r);
        }
    }

}  // namespace todo
