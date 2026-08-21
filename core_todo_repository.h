#pragma once

/*
* 持久化保存文件，JSON文件读写、增删改查、过滤
* 数据保存于%APPDATA%\To-do\data.json
*/

#include "stdafx.h"

#include "core_todo_priority.h"

namespace todo::core
{
	enum class kFilter { Active, Completed, Overdue, All };

	class TodoRepository
	{
	public:
		TodoRepository(const std::string& path):path_(path)
		{
			// 如果目标位置不存在数据文件，则创建一个空的文件
			if (!std::filesystem::exists(path_))
			{
				std::ofstream datafile(path_);
				datafile << BuildSampleData();
				if (!datafile.is_open())
					throw Error("无法在目标目录创建数据文件，请检查权限或重试");
				datafile.close();
			}
			// 存在则验证数据文件是否为合法的json文件
			else
			{
				std::ifstream datafile(path_);
				if (!datafile.is_open())
					throw Error("无法在目标目录读取数据文件，请检查权限或重试");
				nlohmann::json js;
				try { datafile >> js; }
				catch (const std::exception& e)
				{
					std::string mes = e.what();
					throw Error(mes);
				}
				if (!js.is_object())
					throw Error("非法Json格式文件");
				datafile.close();
			}
		}

		bool load()
		{
			items_.clear();
			std::ifstream datafile(path_);
			
			nlohmann::json v;
			datafile >> v;

			if (!v.contains("items") || !v["items"].is_array())return false;
			for (const auto& content : v["items"])
				items_.push_back(FromJson(content));

			return true;
			
		}
		bool save() const 
		{
			nlohmann::json v;
			v["items"] = nlohmann::json::array();
			for (const auto& item : items_)
				v["items"].push_back(ToJson(item));

			std::ofstream datafile(path_);
			if (!datafile.is_open())
				return false;
			datafile << v;
			datafile.close();
			return true;
		}

		void add(const TodoItem& item)
		{
			TodoItem copy(item);
			if (copy.id.empty())copy.id = NewId();
			if (copy.created_at == 0)copy.created_at = copy.updated_at = GetSeconds();
			items_.push_back(copy);
		}
		bool update(const TodoItem& item) 
		{
			for (auto& it : items_)
				if (it.id == item.id)
				{
					it = item;
					it.updated_at = GetSeconds();
					return true;
				}
			return false;
		}
		bool remove(const std::string& id)
		{
			for (auto it = items_.begin(); it != items_.end(); ++it)
			{
				if (it->id == id)
				{
					items_.erase(it);
					return true;
				}
			}
			return false;
		}
		std::optional<TodoItem> find(const std::string& id) const
		{
			for (const auto& it : items_)
				if (it.id == id)return it;
			return std::nullopt;
		}

		std::vector<TodoItem> query(kFilter filter, int64_t now) const
		{
			std::vector<TodoItem> out;
			out.reserve(items_.size());

			for (const auto& item : items_)
				switch (filter)
				{
					case kFilter::Active:
						if (!item.completed && !item.overdue_ack)out.push_back(item);
						break;
					case kFilter::Completed:
						if (item.completed)out.push_back(item);
						break;
					case kFilter::Overdue:
						if (IsOverdue(item, now))out.push_back(item);
						break;
					case kFilter::All:
						out.push_back(item);
						break;
				}
			return SortByPriority(out, now);
		}

		const std::vector<TodoItem>& getItems() const { return items_; }

	private:
		// 首次创建数据文件时写入的示例使用范本：
		// 一条已过期的待确认事项（演示 Markdown 语法）+
		// 一条每日重复类型事项（演示每日多时刻提醒）。
		// 注意：每日示例的 next_remind_at 置 0，由 Application::Initialize 兜底初始化
		// （repository 层不依赖 notifier 层，避免头文件循环包含）。
		static nlohmann::json BuildSampleData()
		{
			const int64_t now = GetSeconds();
			const std::string content =
				"欢迎使用 To-do！这是一条**示例事项**（已过期），用于演示支持的 Markdown 语法：\n"
				"\n"
				"**粗体** 与 *斜体* 与 ***粗斜体***\n"
				"\n"
				"- 无序列表项 A\n"
				"- 无序列表项 B\n"
				"\n"
				"1. 有序列表项 一\n"
				"2. 有序列表项 二\n"
				"\n"
				"- [x] 已完成的任务清单\n"
				"- [ ] 未完成的任务清单\n"
				"\n"
				"行内链接：[打开示例页面](https://example.com)\n"
				"\n"
				"多行段落的第一行\n"
				"第二行（预览中显示为换行）\n"
				"\n"
				"点按右上角「确认过期」或删除本示例后，即可开始使用。";
			const std::string daily_content =
				"每天 09:00 / 15:00 / 21:00 提醒喝水。\n"
				"\n"
				"**每日类型**会每天自动提醒，无需重新设置；\n"
				"勾选完成后即停止提醒。";
			return nlohmann::json{
				{"items", nlohmann::json::array({
					nlohmann::json{
						{"id", "sample-welcome-001"},
						{"title", "欢迎使用 To-do（示例 · 已过期待确认）"},
						{"content", content},
						{"user_priority", 3},
						{"due_at", now - 86400},
						{"created_at", now},
						{"updated_at", now},
						{"completed", false},
						{"overdue_ack", false},
						{"notified_1d", true},
						{"notified_1h", true},
						{"repeat_type", "none"},
						{"repeat_times", nlohmann::json::array()},
						{"next_remind_at", 0},
					},
					nlohmann::json{
						{"id", "sample-daily-001"},
						{"title", "每日喝水（示例 · 每日重复提醒）"},
						{"content", daily_content},
						{"user_priority", 2},
						{"due_at", 0},
						{"created_at", now},
						{"updated_at", now},
						{"completed", false},
						{"overdue_ack", false},
						{"notified_1d", false},
						{"notified_1h", false},
						{"repeat_type", "daily"},
						{"repeat_times", std::vector<std::string>{"09:00", "15:00", "21:00"}},
						{"next_remind_at", 0},
					}
				})}
			};
		}

		std::string path_;
		std::vector<TodoItem> items_;
	};

	// 过滤模式名 → 中文显示名（供 UI 使用）
	inline const char* FilterName(kFilter f)
	{
		switch (f)
		{
			case kFilter::Active: return "进行中";
			case kFilter::Completed: return "已完成";
			case kFilter::Overdue: return "已过期";
			case kFilter::All: return "全部";
		}
		return "进行中";
	}
}