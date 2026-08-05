#include "stdafx.h"

#include "ui_todo_mainwindow.h"

#include <shellapi.h>
#include <sys/stat.h>

#include "util_todo_autostart.h"
#include "util_todo_singleinstance.h"
#include "ui_todo_toastwindow.h"

using namespace todo::util;

namespace todo::ui
{
    namespace
    {
        constexpr UINT_PTR kTimerReminder = 1;      // 每分钟提醒检查
        constexpr UINT_PTR kTimerIntervalMs = 60000;
        constexpr UINT kTrayMsg = WM_APP + 2;       // 托盘回调消息
        constexpr UINT kInitWebViewMsg = WM_APP + 3; // 消息循环运行后初始化 WebView2
        constexpr UINT kTrayId = 1;

        // 托盘菜单项 ID
        enum : UINT_PTR
        {
            IDM_SHOW = 1001,
            IDM_SWITCH_VIEW,
            IDM_NEW_ITEM,
            IDM_AUTOSTART,
            IDM_EXIT,
        };

        // 从静态 WindowProc 取 MainWindow 实例
        MainWindow* FromHwnd(HWND hwnd)
        {
            return reinterpret_cast<MainWindow*>( GetWindowLongPtrW(hwnd, GWLP_USERDATA) );
        }

        std::wstring Utf8ToW(const std::string& s)
        {
            if (s.empty()) return {};
            int n = MultiByteToWideChar(CP_UTF8, 0, s.data(),
                static_cast<int>( s.size() ), nullptr, 0);
            std::wstring out(n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>( s.size() ),
                out.data(), n);
            return out;
        }
    }

    MainWindow::MainWindow(Application& app) : app_(app) {}

    MainWindow::~MainWindow()
    {
        RemoveTrayIcon();
    }

    bool MainWindow::RegisterClass()
    {
        static bool done = []
            {
                WNDCLASSEXW wc = {};
                wc.cbSize = sizeof(wc);
                wc.lpfnWndProc = WindowProc;
                wc.hInstance = GetModuleHandleW(nullptr);
                wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>( IDC_ARROW ));
                wc.hbrBackground = reinterpret_cast<HBRUSH>( COLOR_WINDOW + 1 );
                wc.lpszClassName = kMainWindowClass;
                return RegisterClassExW(&wc) != 0;
            }( );
        return done;
    }

    bool MainWindow::Create(const std::wstring& web_root, int width, int height)
    {
        if (web_root.empty())
            throw Error("Web目录丢失！");
        if (!RegisterClass()) return false;
        web_root_ = web_root;

        // 位置记忆：有记录用记录值，否则居中于工作区
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        RECT saved;
        if (LoadWindowPos(saved))
        {
            x = saved.left;
            y = saved.top;
        }
        else
        {
            RECT work;
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            x = ( work.right - width ) / 2;
            y = ( work.bottom - height ) / 2;
        }

        // 无边框窗口：隐藏系统标题栏/最小化/最大化/关闭按钮，
        // 由页面内自定义标题栏（.titlebar）提供这些功能；
        // WS_EX_APPWINDOW 保证任务栏有按钮。
        hwnd_ = CreateWindowExW(
            WS_EX_APPWINDOW, kMainWindowClass, L"To-do",
            WS_POPUP, x, y, width, height,
            nullptr, nullptr, GetModuleHandleW(nullptr), this);
        if (!hwnd_) return false;

        // 集成 WebView：延迟到消息循环运行后再初始化，确保 WebView2 环境
        // 创建完成回调在 UI 线程派发（调用线程有消息泵时才满足），
        // 避免后续 CreateController/Resize/Navigate 跑在后台 STA 线程。
        PostMessageW(hwnd_, kInitWebViewMsg, 0, 0);

        ApplyRoundCorners(width, height);  // 无边框窗口圆角
        AddTrayIcon();
        // 每分钟定时器：提醒检查
        SetTimer(hwnd_, kTimerReminder, kTimerIntervalMs, nullptr);
        return true;
    }

    void MainWindow::SetupAppCallbacks()
    {
        app_.SetPushFn([this](const std::string& json_text)
            {
                webview_.PostJson(json_text);  // 应用层 → 页面
            });
        app_.SetViewChangeFn([this](ViewMode)
            {
                ApplyViewMode();  // 调整窗口尺寸 + 导航
            });
        app_.SetToastFn([](const Reminder& r)
            {
                ShowToast(Utf8ToW(r.title), Utf8ToW(r.body));
            });
    }

    void MainWindow::NavigateCurrentPage()
    {
        webview_.Navigate(app_.views().Page());
    }

    void MainWindow::InitWebView()
    {
        // 集成 WebView（异步初始化，完成后导航当前视图页面）
        webview_.Initialize(
            hwnd_, web_root_,
            [this](const std::string& json_text)
            {
                app_.HandleWebMessage(json_text);  // 页面消息 → 应用层
            },
            [this]()
            {
                SetupAppCallbacks();
                NavigateCurrentPage();
            });
    }

    void MainWindow::HandleWindowControl(const std::string& json_text)
    {
        try
        {
            auto msg = nlohmann::json::parse(json_text);
            const std::string action = msg.value("action", "");
            if (action == "minimize")
            {
                ShowWindow(hwnd_, SW_MINIMIZE);
            }
            else if (action == "maximize")
            {
                if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
                else ShowWindow(hwnd_, SW_MAXIMIZE);
            }
            else if (action == "close")
            {
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);  // 与系统关闭一致：隐藏到托盘
            }
            else if (action == "moveBy")
            {
                // drag: move window by delta (per-frame from JS titlebar)
                const int dx = msg.value("dx", 0);
                const int dy = msg.value("dy", 0);
                if (dx || dy)
                {
                    RECT r;
                    GetWindowRect(hwnd_, &r);
                    SetWindowPos(hwnd_, nullptr, r.left + dx, r.top + dy, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
        catch (...)
        {
        }
    }

    void MainWindow::ApplyViewMode()
    {
        const auto& vc = app_.views();
        // 最大化状态下 SetWindowPos 只改还原位置、窗口仍保持最大化，
        // 先还原再设尺寸，保证"放大后切视图能变回预设小尺寸"
        if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        RECT r;
        GetWindowRect(hwnd_, &r);
        // 保持窗口左上角位置，仅改尺寸
        SetWindowPos(hwnd_, nullptr, r.left, r.top, vc.WindowWidth(),
            vc.WindowHeight(), SWP_NOZORDER | SWP_NOACTIVATE);
        NavigateCurrentPage();
    }

    void MainWindow::HandleSecondInstance()
    {
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    }

    void MainWindow::ApplyRoundCorners(int width, int height)
    {
        // Win11+：DWM 平滑圆角（DWMWA_WINDOW_CORNER_PREFERENCE = 33，ROUND = 2）
        if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll"))
        {
            using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
            if (auto fn = reinterpret_cast<Fn>( GetProcAddress(dwm, "DwmSetWindowAttribute") ))
            {
                const DWORD pref = 2;
                fn(hwnd_, 33, &pref, sizeof(pref));
            }
        }
        // 物理裁剪圆角（所有 Windows 版本兜底；最大化时由 UpdateCornerRgn 变直角）
        UpdateCornerRgn(width, height);
    }

    void MainWindow::UpdateCornerRgn(int width, int height)
    {
        if (IsZoomed(hwnd_))
        {
            SetWindowRgn(hwnd_, nullptr, TRUE);  // 最大化用直角（贴满工作区）
            return;
        }
        constexpr int kCornerRadius = 12;
        HRGN rgn = CreateRoundRectRgn(0, 0, width + 1, height + 1,
            kCornerRadius, kCornerRadius);
        SetWindowRgn(hwnd_, rgn, TRUE);
    }

    bool MainWindow::AddTrayIcon()
    {
        NOTIFYICONDATAW nid = {};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = kTrayId;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        nid.uCallbackMessage = kTrayMsg;
        nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), L"APPICON");
        if (!nid.hIcon) nid.hIcon = LoadIconW(nullptr, reinterpret_cast<LPCWSTR>( IDI_APPLICATION ));  // 无图标资源时兜底
        wcsncpy_s(nid.szTip, L"To-do 待办", _TRUNCATE);
        // 先清理可能残留的同 ID 图标（程序异常退出时 NIM_DELETE 未执行会留下"幽灵"图标），
        // 再添加，避免用户点到无效的旧图标
        Shell_NotifyIconW(NIM_DELETE, &nid);
        return Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    }

    void MainWindow::RemoveTrayIcon()
    {
        if (!hwnd_) return;
        NOTIFYICONDATAW nid = {};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = kTrayId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
    }

    void MainWindow::ShowTrayMenu()
    {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, IDM_SHOW, L"显示/隐藏");
        AppendMenuW(menu, MF_STRING, IDM_SWITCH_VIEW, L"切换视图");
        AppendMenuW(menu, MF_STRING, IDM_NEW_ITEM, L"新建事项");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        // 自启动开关（勾选 + 文字显示当前状态）
        const bool autostart = IsAutostartEnabled();
        UINT flags = MF_STRING;
        if (autostart) flags |= MF_CHECKED;
        AppendMenuW(menu, flags, IDM_AUTOSTART,
            autostart ? L"开机自启动（已开启）" : L"开机自启动（已关闭）");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出");

        POINT pt;
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd_);
        // 注意：不能带 TPM_RETURNCMD——该模式下菜单只返回命令 ID 而不发 WM_COMMAND，
        // 且此处未处理返回值，会导致点击菜单项（如退出）完全无反应。
        // 不带 TPM_RETURNCMD 时，选中菜单项会向 hwnd_ 发 WM_COMMAND，由 WindowProc 处理。
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTBUTTON, pt.x, pt.y, 0,
            hwnd_, nullptr);
        DestroyMenu(menu);
    }

    void MainWindow::SaveWindowPos()
    {
        RECT r;
        if (!GetWindowRect(hwnd_, &r)) return;
        // 忽略最小化/托盘隐藏时的异常位置
        if (IsIconic(hwnd_) || r.left < -32000) return;
        HKEY key;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\To-do", 0, nullptr, 0,
            KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
            return;
        DWORD left = r.left, top = r.top;
        RegSetValueExW(key, L"WinLeft", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&left), sizeof(left));
        RegSetValueExW(key, L"WinTop", 0, REG_DWORD,
            reinterpret_cast<const BYTE*>(&top), sizeof(top));
        RegCloseKey(key);
    }

    bool MainWindow::LoadWindowPos(RECT& out)
    {
        HKEY key;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\To-do", 0, KEY_READ,
            &key) != ERROR_SUCCESS)
            return false;
        DWORD left = 0, top = 0, size = sizeof(DWORD);
        LONG rc1 = RegQueryValueExW(key, L"WinLeft", nullptr, nullptr,
            reinterpret_cast<LPBYTE>( &left ), &size);
        LONG rc2 = RegQueryValueExW(key, L"WinTop", nullptr, nullptr,
            reinterpret_cast<LPBYTE>( &top ), &size);
        RegCloseKey(key);
        if (rc1 != ERROR_SUCCESS || rc2 != ERROR_SUCCESS) return false;
        out.left = static_cast<LONG>( left );
        out.top = static_cast<LONG>( top );
        return true;
    }

    LRESULT CALLBACK MainWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wp,
        LPARAM lp)
    {
        MainWindow* self = FromHwnd(hwnd);
        switch (msg)
        {
            case WM_NCCREATE:
            {
                auto* cs = reinterpret_cast<CREATESTRUCTW*>( lp );
                auto* win = static_cast<MainWindow*>( cs->lpCreateParams );
                SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                    reinterpret_cast<LONG_PTR>( win ));
                win->hwnd_ = hwnd;
                return TRUE;
            }
            case WM_GETMINMAXINFO:
            {
                // 无边框窗口：最大化限制在工作区（不遮任务栏）
                auto* mmi = reinterpret_cast<MINMAXINFO*>( lp );
                RECT work;
                SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
                mmi->ptMaxPosition.x = work.left;
                mmi->ptMaxPosition.y = work.top;
                mmi->ptMaxSize.x = work.right - work.left;
                mmi->ptMaxSize.y = work.bottom - work.top;
                return 0;
            }
            case WM_SIZE:
                if (self && wp != SIZE_MINIMIZED)
                {
                    // WebView 跟随窗口尺寸
                    self->webview_.Resize(LOWORD(lp), HIWORD(lp));
                    // 圆角跟随窗口尺寸（最大化时直角）
                    self->UpdateCornerRgn(LOWORD(lp), HIWORD(lp));
                }
                return 0;
            case WM_TIMER:
                if (self && wp == kTimerReminder)
                {
                    self->app_.OnTimerTick();  // 提醒检查
                }
                return 0;
            case kInitWebViewMsg:
                if (self) self->InitWebView();
                return 0;
            case kWebMessageMsg:
                // WebView 页面消息（WebView 回调线程投递，这里在 UI 线程处理）
            {
                auto* msg = reinterpret_cast<std::wstring*>( wp );
                if (msg && self)
                {
                    int n = WideCharToMultiByte(CP_UTF8, 0, msg->c_str(), -1,
                        nullptr, 0, nullptr, nullptr);
                    std::string utf8(n > 0 ? n - 1 : 0, '\0');
                    WideCharToMultiByte(CP_UTF8, 0, msg->c_str(), -1,
                        utf8.data(), n, nullptr, nullptr);
                    // 页面自定义标题栏的窗口控制消息在此拦截（UI 线程处理）
                    if (utf8.find("windowControl") != std::string::npos)
                    {
                        self->HandleWindowControl(utf8);
                    }
                    else
                    {
                        self->app_.HandleWebMessage(utf8);
                    }
                }
                delete msg;
                return 0;
            }
            case kTrayMsg:
                if (!self) break;
                if (LOWORD(lp) == WM_RBUTTONUP)
                {
                    self->ShowTrayMenu();
                }
                else if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK)
                {
                    // 单击/双击托盘图标都恢复窗口（很多用户习惯单击）
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                }
                return 0;
            case WM_COMMAND:
                if (!self) break;
                switch (LOWORD(wp))
                {
                    case IDM_SHOW:
                        if (IsWindowVisible(hwnd) && !IsIconic(hwnd))
                        {
                            ShowWindow(hwnd, SW_HIDE);
                        }
                        else
                        {
                            ShowWindow(hwnd, SW_RESTORE);
                            SetForegroundWindow(hwnd);
                        }
                        break;
                    case IDM_SWITCH_VIEW:
                    {
                        // 视图切换：当前是简洁则切详细，反之亦然
                        ViewMode next =
                            self->app_.views().mode() == ViewMode::Compact
                            ? ViewMode::Detail
                            : ViewMode::Compact;
                        self->app_.SetViewMode(next);
                        break;
                    }
                    case IDM_NEW_ITEM:
                        self->app_.SetViewMode(ViewMode::Detail);
                        break;
                    case IDM_AUTOSTART:
                    {
                        bool enabled = !IsAutostartEnabled();
                        SetAutostart(enabled);  // 切换开机自启
                        break;
                    }
                    case IDM_EXIT:
                        DestroyWindow(hwnd);
                        break;
                }
                return 0;
            case kSecondInstanceMsg:
                if (self) self->HandleSecondInstance();
                return 0;
            case WM_CLOSE:
                // 关闭按钮：最小化到托盘（进程常驻，通知照常）
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            case WM_EXITSIZEMOVE:
                // 拖动/缩放结束才保存位置：拖拽过程中 WM_MOVING/WM_SIZE 高频触发，
                // 若每次移动都写注册表（RegCreateKeyEx/RegSetValueEx）会拖慢 UI 线程，
                // 表现为拖拽卡顿、托盘/退出无响应
                if (self) self->SaveWindowPos();
                return 0;
            case WM_DESTROY:
                if (self)
                {
                    self->SaveWindowPos();
                    self->RemoveTrayIcon();
                }
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    int MainWindow::RunMessageLoop()
    {
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return static_cast<int>( msg.wParam );
    }
}