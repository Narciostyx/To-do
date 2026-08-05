#pragma once

/*
* 定义配置结构体Config，保存软件的基本配置信息（json格式）
*/

#include "stdafx.h"

#include <ShlObj.h>

#include "core_todo_error.h"

namespace todo::core
{
	/*
	* path_ 配置文件所在路径
	* content_ 配置文件json内容
	* 下为具体配置文件该包含的项：
	* version_ 版本
	* datafile_ 程序数据保存路径
	*/
	class Config
	{
	public:
		Config()
		{
			// 如果当前不存在配置文件，则创建默认配置文件
			if (!std::filesystem::exists(path_))
			{
				std::ofstream configfile(path_);
				if (!configfile.is_open())
					throw Error("无法创建配置文件，请检查权限或重试");
				content_ = getInitContent();
				configfile << content_;
				configfile.close();
			}
			// 存在配置文件，读取配置文件内容
			else
			{
				std::ifstream configfile(path_);
				if (!configfile.is_open())
					throw Error("无法读取配置文件，请检查权限或重试");
				// 检查配置文件是否为合法的json文件
				configfile >> content_;
				if (!content_.is_object())
					throw Error("非法的Json格式");
				else
				{
					try
					{
						datapath_ = content_.at("DataPath");
					} catch (const std::exception& e)
					{
						configfile.close();
						throw Error(e.what());
					}
				}
				configfile.close();
			}
		}

		auto getAttr(const std::string& attr) { return content_.value(attr, nlohmann::json{}); }

	private:
		// 配置文件固定放在 exe 所在目录（绝对路径）
		static std::string GetExeDirConfigPath()
		{
			std::wstring dir = GetExePath();
			const size_t pos = dir.find_last_of(L"\\/");
			if (pos != std::wstring::npos) dir = dir.substr(0, pos + 1);
			return WcharToUtf8(dir + L"config.json");
		}
		const std::string path_ = GetExeDirConfigPath();
		nlohmann::json content_;

		std::string version_ = "1.0.0";
		std::string datapath_;

		nlohmann::json getInitContent()
		{
			datapath_ = getInitPath();

			return nlohmann::json{
				{"Version",version_ },
				{"DataPath",datapath_ }
			};
		}

		std::string getInitPath()
		{
			wchar_t buf[MAX_PATH];
			std::string path;

			if (SUCCEEDED(SHGetFolderPath(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf)))
			{
				std::wstring dir(buf);
				dir += L"\\To-do";
				CreateDirectory(dir.c_str(), nullptr);
				path = WcharToUtf8(dir) + "\\data.json";
			}
			else
			{
				path = ".\\data.json";
			}

			return path;
		}
	};
}