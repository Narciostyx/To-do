#pragma once

#include "stdafx.h"

#include <ctime>      // localtime_s / mktime（本地时区时刻计算）
#include <algorithm>  // std::sort（NextDailyRemind 排序时刻）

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

    // ==================== 每日重复提醒排程 ====================

    // 本地时区"今天 0 点"的 Unix 秒（每日提醒按本地时间计算）
    inline int64_t LocalMidnight(int64_t now_seconds)
    {
        const time_t t = static_cast<time_t>(now_seconds);
        struct tm tm_now{};
        localtime_s(&tm_now, &t);
        tm_now.tm_hour = 0; tm_now.tm_min = 0; tm_now.tm_sec = 0;
        return static_cast<int64_t>(mktime(&tm_now));
    }

    // 解析 "HH:MM" → 当日 0 点起的秒偏移；非法返回 -1
    inline int64_t ParseHM(const std::string& hm)
    {
        const size_t colon = hm.find(':');
        if (colon == std::string::npos) return -1;
        const std::string hs = hm.substr(0, colon);
        const std::string ms = hm.substr(colon + 1);
        if (hs.empty() || ms.empty() || hs.size() > 2 || ms.size() > 2) return -1;
        int h = 0, m = 0;
        for (char c : hs) { if (c < '0' || c > '9') return -1; h = h * 10 + (c - '0'); }
        for (char c : ms) { if (c < '0' || c > '9') return -1; m = m * 10 + (c - '0'); }
        if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
        return h * 3600LL + m * 60LL;
    }

    // 把 Unix 秒格式化为本地 "HH:MM"（提醒正文展示用）
    inline std::string FormatHM(int64_t ts)
    {
        const time_t t = static_cast<time_t>(ts);
        struct tm tm_now{};
        localtime_s(&tm_now, &t);
        std::ostringstream oss;
        if (tm_now.tm_hour < 10) oss << '0';
        oss << tm_now.tm_hour << ':';
        if (tm_now.tm_min < 10) oss << '0';
        oss << tm_now.tm_min;
        return oss.str();
    }

    // 计算下一个提醒时刻：times 中今天第一个严格晚于 now 的时刻；
    // 今天的时刻全部已过 → 明天第一个时刻；times 为空或全部非法 → 0（不提醒）。
    // 供提醒检查与保存排程共用（public，todo_application 亦调用）。
    inline int64_t NextDailyRemind(const std::vector<std::string>& times, int64_t now_seconds)
    {
        std::vector<int64_t> offs;
        for (const auto& t : times)
        {
            const int64_t o = ParseHM(t);
            if (o >= 0) offs.push_back(o);
        }
        if (offs.empty()) return 0;
        std::sort(offs.begin(), offs.end());
        const int64_t mid = LocalMidnight(now_seconds);
        for (const int64_t o : offs)
        {
            const int64_t ts = mid + o;
            if (ts > now_seconds) return ts;
        }
        return mid + kOneDaySeconds + offs.front();  // 明天第一个时刻
    }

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
            // 已完成的事项不提醒（每日任务勾选完成即停止提醒）
            if (item.completed) continue;

            // —— 每日重复类型：到点提醒一次，然后滚动到下一个时刻（一天可多次）——
            if (item.repeat_type == "daily")
            {
                if (item.next_remind_at > 0 && now_seconds >= item.next_remind_at)
                {
                    out.push_back({ item.id, item.title,
                                   "每日提醒（" + FormatHM(item.next_remind_at) + "），请及时处理" });
                    item.next_remind_at = NextDailyRemind(item.repeat_times, now_seconds);
                    changed = true;
                }
                continue;
            }

            // —— 一次性类型：提前 1 天 / 1 小时提醒 ——
            // 无截止时间或已确认过期的不提醒（已过期由 UI 标红处理）
            if (item.due_at <= 0 || item.overdue_ack) continue;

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
