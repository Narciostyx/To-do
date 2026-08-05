#pragma once

/*
* 主窗口：Win32 窗口 + 托盘 + 定时器 + WebView 集成
* 1. 注册/创建主窗口（类名 TodoMainWindow，供单实例消息查找）
* 2. 承载 WebView2，把页面消息转交给 Application，并把回调注入 App
* 3. 托盘图标 + 菜单（显示/隐藏、切换视图、新建、自启动开关、退出）
* 4. 每分钟定时器 → Application::OnTimerTick（提醒检查）
* 5. 视图切换：调整窗口尺寸 + 导航对应页面
* 6. 关闭按钮 → 最小化到托盘（进程常驻）；窗口位置记忆（注册表）
*/

#include "stdafx.h"

#include "todo_application.h"
#include "ui_todo_webview.h"

namespace todo::ui
{
    class MainWindow
    {
    public:
        MainWindow(Application& app);
        ~MainWindow();

        // 创建并显示主窗口；web_root 为 web/ 目录（虚拟主机映射用）
        bool Create(const std::wstring& web_root, int width, int height);
        HWND hwnd() const { return hwnd_; }

        // 供 WinMain 调用：进入消息循环（返回退出码）
        static int RunMessageLoop();

        // 单实例消息处理（kSecondInstanceMsg 由 WindowProc 调）
        void HandleSecondInstance();

        // 页面自定义标题栏按钮消息（windowControl: minimize/maximize/close）
        void HandleWindowControl(const std::string& json_text);

        // 无边框窗口圆角（Win11 DWM + SetWindowRgn 兜底）
        void ApplyRoundCorners(int width, int height);
        // 窗口尺寸变化时更新圆角区域（最大化变直角）
        void UpdateCornerRgn(int width, int height);

    private:
        // 注册窗口类（只注册一次）
        static bool RegisterClass();
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

        // 集成
        void SetupAppCallbacks();   // 注入 push/view_change/toast 回调
        void NavigateCurrentPage(); // 按当前视图导航
        void ApplyViewMode();       // 调整窗口尺寸 + 导航
        void InitWebView();         // 初始化 WebView2（须在消息循环运行后调用）

        // 托盘
        bool AddTrayIcon();
        void RemoveTrayIcon();
        void ShowTrayMenu();        // 弹出右键菜单

        // 窗口位置记忆（注册表 HKCU\Software\To-do\WindowPos）
        void SaveWindowPos();
        // 读取记忆位置；无记录返回 false
        bool LoadWindowPos(RECT& out);

        HWND hwnd_ = nullptr;
        Application& app_;
        WebView webview_;
        std::wstring web_root_;
    };
}