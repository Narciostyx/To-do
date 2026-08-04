#pragma once

#include "stdafx.h"

#include "core_todo_item.h"

namespace todo::core
{
	namespace
	{
		inline constexpr double kWUrgency = 0.7; // 时间紧急权值
		inline constexpr double kWUser = 0.3; // 用户定义权值
	}

	// 剩余时间（小时）→ 紧迫度 U_urg ∈ [0,5]
	inline int UrgencyFromRemainingHours(double hours_left)
	{
		constexpr double kDay = 24.0;
		if (hours_left <= 0.0) return 5;        // 已过期
		if (hours_left <= 1.0) return 5;        // ≤ 1 小时
		if (hours_left <= 1.0 * kDay) return 4; // ≤ 1 天
		if (hours_left <= 3.0 * kDay) return 3; // ≤ 3 天
		if (hours_left <= 7.0 * kDay) return 2; // ≤ 7 天
		if (hours_left <= 14.0 * kDay) return 1;// ≤ 14 天
		return 0;                               // > 14 天
	}

	// 是否已过期（相对 now_seconds）
	inline bool IsOverdue(const TodoItem& item, int64_t now_seconds){ return item.due_at > 0 && item.due_at < now_seconds; }

	// 是否已过期且未确认（置顶+标红的条件）
	inline bool IsOverdueUnacked(const TodoItem& item, int64_t now_seconds){ return IsOverdue(item, now_seconds) && !item.overdue_ack; }

	// 综合优先级 P ∈ [0,5]
	inline double CombinedPriority(const TodoItem& item, int64_t now_seconds)
	{
		// 未设置截止时间（due_at<=0）时无紧迫度，只有用户优先级贡献
		if (item.due_at <= 0)
			return kWUser * static_cast<double>(std::clamp(item.user_priority, 0, 5));
		const double hours_left =
			static_cast<double>( item.due_at - now_seconds ) / 3600.0;
		const double urg = static_cast<double>( UrgencyFromRemainingHours(hours_left) );
		const double usr = static_cast<double>(
			std::clamp(item.user_priority, 0, 5) );
		return kWUrgency * urg + kWUser * usr;
	}

	// 排序比较器：返回 true 表示 lhs 应排在 rhs 前面
	struct SortCmp
	{
		int64_t now_seconds;
		bool operator()(const TodoItem& lhs, const TodoItem& rhs) const
		{
			const bool l_over = IsOverdueUnacked(lhs, now_seconds);
			const bool r_over = IsOverdueUnacked(rhs, now_seconds);
			if (l_over != r_over) return l_over;  // 过期未确认置顶
			const double lp = CombinedPriority(lhs, now_seconds);
			const double rp = CombinedPriority(rhs, now_seconds);
			if (lp != rp) return lp > rp;         // P 降序
			if (lhs.due_at != rhs.due_at) return lhs.due_at < rhs.due_at;  // 截止早的在前
			return lhs.created_at < rhs.created_at;
		}
	};

	// 便捷函数：按规则排序（拷贝复制一份）
	inline std::vector<TodoItem> SortByPriority(const std::vector<TodoItem>& items,
		int64_t now_seconds)
	{
		std::vector<TodoItem> out = items;
		std::sort(out.begin(), out.end(), SortCmp{ now_seconds });
		return out;
	}

}