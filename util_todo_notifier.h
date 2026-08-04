#pragma once

#include "stdafx.h"

#include "core_todo_repository.h"

namespace todo::util
{
    namespace
    {
        inline constexpr int64_t kOneDaySeconds = 24 * 3600;
        inline constexpr int64_t kOneHourSeconds = 3600;
    }

    // 一条待展示的提醒
    struct Reminder
    {
        std::string id;    // 对应事项 id
        std::string title; // 事项名称
        std::string body;  // 提醒正文（如"距离截止还有 1 小时"）
    };

    // 检查一遍所有事项，返回需要弹出的提醒，并把已触发的标记写回仓库
    // now_seconds 为当前时间（Unix 秒），便于测试注入固定时间
    inline std::vector<Reminder> CheckReminders(todo::core::TodoRepository& repo, int64_t now_seconds)
    {
        std::vector<Reminder> out;
        // 遍历副本，修改后按 id 回写（不能直接改 repo.All() 的 const 引用）
        std::vector<todo::core::TodoItem> items = repo.getItems();
        bool changed = false;

        for (auto& item : items)
        {
            // 无截止时间或已完成的事项不提醒
            if (item.due_at <= 0 || item.completed || item.overdue_ack) continue;

            // 距离截止的剩余秒数
            const int64_t remain = item.due_at - now_seconds;
            if (remain <= 0) continue;  // 已过期：不发"提前"提醒，由 UI 标红处理

            // —— 提前 1 小时提醒（优先）：剩余不足 1 小时只发这一条 ——
            if (!item.notified_1h && remain <= kOneHourSeconds)
            {
                item.notified_1h = true;
                changed = true;
                out.push_back({ item.id, item.title,
                               "距截止时间不足 1 小时，请尽快处理" });
            }
            // —— 提前 1 天提醒：仅当剩余时间在 1 小时 ~ 1 天之间（未进入 1h 窗口）——
            else if (!item.notified_1d && remain > kOneHourSeconds &&
                remain <= kOneDaySeconds)
            {
                item.notified_1d = true;
                changed = true;
                out.push_back({ item.id, item.title,
                               "距截止时间不足 1 天，请留意" });
            }
        }

        if (changed)
        {
            for (const auto& item : items) repo.update(item);  // 回写标记
            repo.save();                                       // 立即落盘防丢
        }
        return out;
    }
}