#pragma once

/*预编译头*/

#include <Windows.h>

#include <iostream>
#include <chrono>
#include <string>
#include <random>
#include <vector>
#include <optional>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <functional>

#include <nlohmann/json.hpp>

/*
* 下为公用辅助函数定义
* 注：Windows宽字符默认使用UTF-16
*/

namespace todo::core
{
	// UTF-16转UTF-8
	inline std::string WcharToUtf8(const std::wstring& ws)
	{
		if (ws.empty()) return {};
		int n = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>( ws.size() ),
			nullptr, 0, nullptr, nullptr);
		std::string out(n, '\0');
		WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>( ws.size() ),
			out.data(), n, nullptr, nullptr);
		return out;
	}
	// UTF-8转UTF-16
	inline std::wstring Utf8ToWchar(const std::string& s)
	{
		if (s.empty()) return {};
		int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>( s.size() ),
			nullptr, 0);
		std::wstring out(n, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>( s.size() ),
			out.data(), n);
		return out;
	}
	// 获取当前时间
	inline int64_t GetSeconds()
	{
		return static_cast<int64_t>(
			std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::system_clock::now().time_since_epoch() )
			.count() );
	}
	// 从json文件安全获取字符串数据
	inline std::string SafeString(const nlohmann::json& v, const char* key)
	{
		if (v.is_object() && v.contains(key) && v[key].is_string())
			return v[key].get<std::string>();
		return {};
	}
	// 从json文件安全获取64位int型数据
	inline int64_t SafeInt64(const nlohmann::json& v, const char* key)
	{
		if (v.is_object() && v.contains(key) && v[key].is_number())
			return v[key].get<int64_t>();
		return 0;
	}
	// 从json文件安全获取布尔值
	inline bool SafeBool(const nlohmann::json& v, const char* key, bool def/*默认值*/)
	{
		if (v.is_object() && v.contains(key) && v[key].is_boolean())
			return v[key].get<bool>();
		return def;
	}
	// 获取当前可执行文件的完整路径
	inline std::wstring GetExePath()
	{
		wchar_t buf[MAX_PATH]{ };
		GetModuleFileName(nullptr, buf, MAX_PATH);
		return buf;
	}
}