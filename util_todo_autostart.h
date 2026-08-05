#pragma once

/*
* 此文件实现开机自启动
*/

#include "stdafx.h"

namespace todo::util
{
	namespace
	{
		// 注册表路径：HKCU\kRunKeyPath
		inline const wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
		inline const wchar_t kValueName[] = L"To-do";
	}
	// 检查当前是否设置自启动
	inline bool IsAutostartEnabled()
	{
		HKEY key = nullptr;
		if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &key) !=
			ERROR_SUCCESS)
			return false;
		wchar_t buf[1024] = {};
		DWORD size = sizeof(buf);
		DWORD type = 0;
		LONG rc = RegQueryValueExW(key, kValueName, nullptr, &type,
			reinterpret_cast<LPBYTE>( buf ), &size);
		RegCloseKey(key);
		if (rc != ERROR_SUCCESS || type != REG_SZ) return false;
		// 兼容两种注册值：旧的裸路径与新的带 --silent（静默启动）
		std::wstring exe_quoted = L"\"" + GetExePath() + L"\"";
		return  ( exe_quoted + L" --silent" ) == buf;
	}
	// 设置自启动
	inline bool SetAutostart(bool enable)
	{
		HKEY key = nullptr;
		if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE,
			&key) != ERROR_SUCCESS)
			return false;
		
		LONG rc;
		if (enable)
		{
			// 开机自启动使用静默模式：不弹窗、后台驻留托盘
			std::wstring cmd = L"\"" + GetExePath() + L"\" --silent";
			rc = RegSetValueExW(key, kValueName, 0, REG_SZ,
				reinterpret_cast<const BYTE*>( cmd.c_str() ),
				static_cast<DWORD>( ( cmd.size() + 1 ) * sizeof(wchar_t) ));
		}
		else
		{
			// 删除键值即取消自启
			rc = RegDeleteValueW(key, kValueName);
			if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;  // 本来就没有
		}
		RegCloseKey(key);
		return rc == ERROR_SUCCESS;
	}
}
