#pragma once

/*
* 定义待定事项基本数据结构TodoItem
* 辅助生成UUID函数NewId的GetSeconds
* 安全获取json文件内容的辅助函数SafeString、SafeInt64、SafeBool，若非法则返回默认值
* (json)<->(TodoItem) FromJson ToJson
*/
#include "stdafx.h"

#include "core_todo_error.h"

namespace todo
{
	namespace core
	{
		struct TodoItem
		{
			std::string id = "";              // UUID（时间戳 + 随机数）
			std::string title = "";           // 事项名称
			std::string content = "";         // markdown 源码（UTF-8）
			int         user_priority = 0;  // 用户设置优先级 0-5（0 最低，5 最高）
			int64_t     due_at = 0;      // 截止时间（Unix 秒）
			int64_t     created_at = 0;  // 设置时间 = 创建时间
			int64_t     updated_at = 0;  // 最近修改时间
			bool        completed = false;   // 是否完成（默认不显示，保留数据）
			bool        overdue_ack = false; // 过期是否已确认（确认后不置顶、不显示）
			bool        notified_1d = false; // 已发送"提前 1 天"提醒
			bool        notified_1h = false; // 已发送"提前 1 小时"提醒

			// —— 重复提醒（可拓展：none / daily / weekly / ...）——
			std::string repeat_type = "none";      // 重复类型："none"=一次性，"daily"=每日
			std::vector<std::string> repeat_times; // 每日提醒时刻数组 "HH:MM"（仅 daily 有效，可多个）
			int64_t     next_remind_at = 0;        // daily：下一次提醒的 Unix 秒（提醒后自动滚动到下一时刻）
		};

		inline std::string NewId()
		{
			static std::mt19937_64 rng{
				static_cast<uint64_t>( std::random_device{}( ) ) ^
				static_cast<uint64_t>( GetSeconds() ) };
			char buf[64];
			snprintf(buf, sizeof(buf), "%llx%016llx",
				static_cast<unsigned long long>( GetSeconds() ),
				static_cast<unsigned long long>( rng() ));
			return buf;
		}


		inline nlohmann::json ToJson(const TodoItem& item)
		{
			return nlohmann::json{
				{"id", item.id},
				{"title", item.title},
				{"content", item.content},
				{"user_priority", item.user_priority},
				{"due_at", item.due_at},
				{"created_at", item.created_at},
				{"updated_at", item.updated_at},
				{"completed", item.completed},
				{"overdue_ack", item.overdue_ack},
				{"notified_1d", item.notified_1d},
				{"notified_1h", item.notified_1h},
				{"repeat_type", item.repeat_type},
				{"repeat_times", item.repeat_times},
				{"next_remind_at", item.next_remind_at},
			};
		}

		inline TodoItem FromJson(const nlohmann::json& v)
		{
			TodoItem item;
			if (!v.is_object()) return item;
			item.id = SafeString(v, "id");
			item.title = SafeString(v, "title");
			item.content = SafeString(v, "content");
			item.user_priority = static_cast<int>( SafeInt64(v, "user_priority") );
			item.due_at = SafeInt64(v, "due_at");
			item.created_at = SafeInt64(v, "created_at");
			item.updated_at = SafeInt64(v, "updated_at");
			item.completed = SafeBool(v, "completed", false);
			item.overdue_ack = SafeBool(v, "overdue_ack", false);
			item.notified_1d = SafeBool(v, "notified_1d", false);
			item.notified_1h = SafeBool(v, "notified_1h", false);
			item.repeat_type = SafeString(v, "repeat_type");
			if (item.repeat_type.empty()) item.repeat_type = "none";
			if (v.is_object() && v.contains("repeat_times") && v["repeat_times"].is_array())
				item.repeat_times = v["repeat_times"].get<std::vector<std::string>>();
			item.next_remind_at = SafeInt64(v, "next_remind_at");
			return item;
		}
	}
}  // namespace