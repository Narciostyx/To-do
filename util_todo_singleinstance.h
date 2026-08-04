#pragma once

/*
* 单例实现保证
* 二次启动消息转发
* 
* 实现：命名互斥体检测是否已有实例；若已有，通过 FindWindowW 找到主窗口
* 并发送自定义消息（WM_APP + kSecondInstanceMsg），随后本进程退出
*/

#include "stdafx.h"

namespace todo
{
    namespace
    {
        HANDLE g_mutex = nullptr;
        const wchar_t* kMutexName = L"Local\\ToDoApp_SingleInstance_Mutex";
    }
}

namespace todo::util
{
    // 主窗口类名（MainWindow 注册）
    inline const wchar_t* kMainWindowClass = L"TodoMainWindow";
    // 自定义消息：二次启动通知主实例（wParam 为启动意图）
    inline constexpr UINT kSecondInstanceMsg = WM_APP + 1;
    // 启动意图
    enum class LaunchIntent : UINT_PTR
    {
        Show,       // 显示/恢复窗口（默认）
        ShowDetail, // 切到详细视图并显示
    };

    // 尝试获取单实例；若已有实例运行则转发意图并返回 false（调用方应退出）。
    // intent 只在"已存在实例"时通过消息转发。
    inline bool AcquireSingleInstance(LaunchIntent intent)
    {
        // CreateMutex 在互斥体已存在时返回 ERROR_ALREADY_EXISTS
        g_mutex = CreateMutexW(nullptr, TRUE, kMutexName);
        if (!g_mutex) return false;
        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            // 已有实例：转发意图
            HWND hwnd = FindWindowW(kMainWindowClass, nullptr);
            if (hwnd)
            {
                PostMessageW(hwnd, kSecondInstanceMsg,
                    static_cast<WPARAM>( intent ), 0);
                // 确保窗口可见
                if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            }
            CloseHandle(g_mutex);
            g_mutex = nullptr;
            return false;
        }
        return true;
    }
    // 释放（进程退出前调用）
    inline void ReleaseSingleInstance()
    {
        if (g_mutex)
        {
            ReleaseMutex(g_mutex);
            CloseHandle(g_mutex);
            g_mutex = nullptr;
        }
    }
}