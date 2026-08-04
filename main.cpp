#include "stdafx.h"

#include <shellapi.h>

#include "todo_application.h"
#include "util_todo_singleinstance.h"
#include "ui_todo_mainwindow.h"
#include "core_todo_config.h"

namespace todo
{
    inline std::wstring FindWebRoot()
    {
        wchar_t buf[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring dir = buf;
        auto pos = dir.find_last_of(L"\\/");
        dir = pos == std::wstring::npos ? L"." : dir.substr(0, pos);

        const std::wstring path = dir + L"\\web";
        DWORD attr = GetFileAttributesW(path.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && ( attr & FILE_ATTRIBUTE_DIRECTORY ))
        {
            return path;
        }
        return L"";
    }
}

void ThrowErrorAndExit(const todo::core::Error& e)
{
    std::wstring mes = todo::core::Utf8ToWchar(e.getMessage());
    MessageBox(nullptr, mes.c_str(), L"To-do 错误", 0);
    exit(-1);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    std::optional<todo::core::Config> config;
    try { config.emplace(); }
    catch (const todo::core::Error& e)
    {
        ThrowErrorAndExit(e);
    }
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool want_detail = false;
    for (int i = 1; i < argc; ++i)
    {
        if (wcscmp(argv[i], L"--detail") == 0) want_detail = true;
        // --autostart 仅作标记，行为与手动启动一致（默认简洁视图）
    }
    if (argv) LocalFree(argv);

    // ---- 单实例：已有实例则转发意图（显示/切详细）并退出 ----
    todo::LaunchIntent intent = want_detail ? todo::LaunchIntent::ShowDetail
        : todo::LaunchIntent::Show;
    if (!todo::AcquireSingleInstance(intent)) return 0;

    // ---- COM 初始化（WebView2 环境创建需要） ----
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool com_ok = SUCCEEDED(hr);

    // ---- 应用状态 + 主窗口 ----
    std::optional<todo::Application> app;
    try {app.emplace(config->getAttr("DataPath")); } catch (const todo::core::Error& e)
    {
        ThrowErrorAndExit(e);
    }
    app->Initialize();

    todo::ui::MainWindow win(*app);
    const int w = app->views().WindowWidth();
    const int h = app->views().WindowHeight();
    try
    {
        if (!win.Create(todo::FindWebRoot(), w, h))
        {
            app->Shutdown();
            if (com_ok) CoUninitialize();
            todo::ReleaseSingleInstance();
            return 1;
        }
    } catch (const todo::Error& e)
    {
        ThrowErrorAndExit(e);
    }

    ShowWindow(win.hwnd(), SW_SHOW);

    // ---- 消息循环 ----
    const int rc = todo::ui::MainWindow::RunMessageLoop();

    // ---- 清理 ----
    app->Shutdown();  // 保存数据
    if (com_ok) CoUninitialize();
    todo::ReleaseSingleInstance();
    return rc;
}