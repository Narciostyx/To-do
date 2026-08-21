#pragma once

/*
* 自绘置顶无边框小窗（右下角弹出），显示 标题+正文，数秒后自动淡出关闭
* 不依赖系统 Toast（无需 AUMID/开始菜单快捷方式），纯 Win32 实现
*/

#include "stdafx.h"

namespace todo::ui
{
    namespace
    {
        constexpr int kToastWidth = 300;
        constexpr int kToastHeight = 84;
        constexpr UINT_PTR kCloseTimer = 1;
        constexpr int kShowMs = 5000;  // 5 秒后自动消失

        const wchar_t* kToastClass = L"TodoToastWindow";

        // 把通知内容存在窗口实例里，供 WM_PAINT 使用
        struct ToastData
        {
            std::wstring title;
            std::wstring body;
        };

        LRESULT CALLBACK ToastProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
        {
            switch (msg)
            {
                case WM_NCCREATE:
                {
                    // 把外部传入的 ToastData 挂到窗口（窗口销毁时释放）
                    auto* cs = reinterpret_cast<CREATESTRUCTW*>( lp );
                    auto* data = static_cast<ToastData*>( cs->lpCreateParams );
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>( data ));
                    return TRUE;
                }
                case WM_PAINT:
                {
                    PAINTSTRUCT ps;
                    HDC hdc = BeginPaint(hwnd, &ps);
                    RECT rc;
                    GetClientRect(hwnd, &rc);

                    // 双缓冲：先在内存 DC 上画，避免闪烁
                    HDC mem = CreateCompatibleDC(hdc);
                    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
                    HGDIOBJ old = SelectObject(mem, bmp);
                    SetBkColor(mem, RGB(217, 167, 44));  // 深黄面板 #D9A72C
                    ExtTextOutW(mem, 0, 0, ETO_OPAQUE, &rc, L"", 0, nullptr);

                    // 标题（加粗，亮色）
                    HFONT title_font =
                        CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, L"Microsoft YaHei UI");
                    // 正文（常规，浅灰）
                    HFONT body_font =
                        CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, L"Microsoft YaHei UI");

                    auto* data = reinterpret_cast<ToastData*>(
                        GetWindowLongPtrW(hwnd, GWLP_USERDATA) );
                    if (data)
                    {
                        SetTextColor(mem, RGB(255, 249, 235));  // 米白 #FFF9EB
                        HGDIOBJ of = SelectObject(mem, title_font);
                        RECT tr = { 12, 10, rc.right - 12, 34 };
                        DrawTextW(mem, data->title.c_str(), -1, &tr,
                            DT_SINGLELINE | DT_LEFT | DT_VCENTER |
                            DT_END_ELLIPSIS);
                        SelectObject(mem, body_font);
                        SetTextColor(mem, RGB(240, 228, 196));  // 浅米 #F0E4C4
                        RECT br = { 12, 36, rc.right - 12, rc.bottom - 8 };
                        DrawTextW(mem, data->body.c_str(), -1, &br,
                            DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
                        SelectObject(mem, of);
                    }

                    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                    SelectObject(mem, old);
                    DeleteObject(bmp);
                    DeleteDC(mem);
                    DeleteObject(title_font);
                    DeleteObject(body_font);
                    EndPaint(hwnd, &ps);
                    return 0;
                }
                case WM_TIMER:
                    if (wp == kCloseTimer)
                    {
                        DestroyWindow(hwnd);  // 超时自动关闭
                    }
                    return 0;
                case WM_LBUTTONDOWN:
                    DestroyWindow(hwnd);  // 点击即关闭
                    return 0;
                case WM_NCDESTROY:
                {
                    // 释放窗口数据
                    auto* data = reinterpret_cast<ToastData*>(
                        GetWindowLongPtrW(hwnd, GWLP_USERDATA) );
                    delete data;
                    return 0;
                }
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        void EnsureToastClassRegistered()
        {
            static bool registered = []
                {
                    WNDCLASSEXW wc = {};
                    wc.cbSize = sizeof(wc);
                    wc.lpfnWndProc = ToastProc;
                    wc.hInstance = GetModuleHandleW(nullptr);
                    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>( IDC_ARROW ));
                    wc.hbrBackground = nullptr;
                    wc.lpszClassName = kToastClass;
                    return RegisterClassExW(&wc) != 0;
                }( );
            (void) registered;
        }
    }

	void ShowToast(const std::wstring& title, const std::wstring& body)
	{
        EnsureToastClassRegistered();
        auto* data = new ToastData{ title, body };  // 窗口销毁时 delete

        // 多显示器：放在主显示器右下角
        RECT work;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int x = work.right - kToastWidth - 16;
        int y = work.bottom - kToastHeight - 16;

        HWND hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,  // 置顶且不抢任务栏焦点
            kToastClass, L"", WS_POPUP, x, y, kToastWidth, kToastHeight,
            nullptr, nullptr, GetModuleHandleW(nullptr), data);
        if (!hwnd)
        {
            delete data;
            return;
        }
        ShowWindow(hwnd, SW_SHOWNA);  // 不激活（不打断用户操作）
        SetTimer(hwnd, kCloseTimer, kShowMs, nullptr);
	}
}