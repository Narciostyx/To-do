#pragma once

/*
* WebView2封装
* 
* 1. 异步创建 WebView2 环境与控制器，嵌入父窗口
* 2. 通过虚拟主机映射把本地 web/ 目录暴露给页面（https://app.todo.local/）
* 3. 桥接页面消息：JS 的 postMessage → MessageHandler 回调
* 4. 向页面推送 JSON（PostWebMessageAsJson）
* 
* 依赖：Microsoft.Web.WebView2 NuGet 包
* 环境数据目录固定到 %LOCALAPPDATA%\To-do\WebView2，避免污染 exe 目录
*/

#include "stdafx.h"

#include <wrl/client.h>
#include <wrl/event.h>
#include <webview2.h>
#include <ShlObj.h>  // SHGetKnownFolderPath（用户数据目录，不依赖环境变量）

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace todo::ui
{
    // page message posted to main window thread (WebView callback -> UI thread)
    inline constexpr UINT kWebMessageMsg = WM_APP + 5;

    namespace
    {
        // 虚拟主机名：页面用 https://app.todo.local/xxx.html 访问本地 web 目录
        const wchar_t* kHostName = L"app.todo.local";

        // WebView2 初始化失败提示：弹出错误框，避免"窗口空白"却无从排查
        inline void ReportWebView2Error(const wchar_t* stage, HRESULT hr)
        {
            wchar_t buf[600];
            swprintf_s(buf,
                L"WebView2 初始化失败（%s）\n"
                L"错误码：0x%08lX\n"
                L"请检查是否已经安装WebView2\n",
                stage, static_cast<unsigned long>( hr ));
            MessageBoxW(nullptr, buf, L"To-do 错误", MB_OK | MB_ICONERROR);
            exit(-1);
        }

        // Explicitly locate WebView2 runtime folder (EdgeWebView):
        // this machine's Edge folder may be broken/missing files, which can
        // stall the loader's auto lookup. Pin to EdgeWebView to bypass.
        // Returns empty on failure (loader auto-lookup as fallback).
        inline std::wstring FindWebView2RuntimeFolder()
        {
            const wchar_t* kRuntimeKey =
                L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\"
                L"{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
            HKEY key = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRuntimeKey, 0, KEY_READ, &key) !=
                ERROR_SUCCESS)
                return L"";
            wchar_t ver[64] = {};
            DWORD size = sizeof(ver);
            DWORD type = 0;
            if (RegQueryValueExW(key, L"pv", nullptr, &type,
                reinterpret_cast<LPBYTE>( ver ), &size) != ERROR_SUCCESS ||
                type != REG_SZ)
            {
                RegCloseKey(key);
                return L"";
            }
            RegCloseKey(key);
            std::wstring folder =
                L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\" +
                std::wstring(ver);
            if (GetFileAttributesW(folder.c_str()) == INVALID_FILE_ATTRIBUTES)
                return L"";
            return folder;
        }

    }

    class WebView
    {
    public:
        // 页面发来消息（原始 JSON 文本）
        using MessageHandler = std::function<void(const std::string& json_text)>;
        // 初始化完成回调（此时可安全 Navigate / PostJson）
        using ReadyHandler = std::function<void()>;

        WebView() = default;
        ~WebView(){ Close(); }

        WebView(const WebView&) = delete;
        WebView& operator=(const WebView&) = delete;

        // 异步初始化：创建环境 + 控制器，完成后调 ready（在 UI 线程回调）
        // on_message 在收到页面消息时调用（UI 线程）
        void Initialize(HWND parent, const std::wstring& web_root,
            MessageHandler on_message, ReadyHandler ready)
        {
            parent_ = parent;
            web_root_ = web_root;
            on_message_ = std::move(on_message);
            ready_ = std::move(ready);

            // WebView2 用户数据目录：%LOCALAPPDATA%\To-do\WebView2
            // 用 Known Folder API 获取，不依赖环境变量：开机自启早期
            // %LOCALAPPDATA% 可能未设置，ExpandEnvironmentStringsW 会原样
            // 返回字面路径 → WebView2 环境创建失败 → 白屏。
            std::wstring user_data = L"\\To-do\\WebView2";
            PWSTR local_appdata = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0,
                nullptr, &local_appdata)))
            {
                user_data = std::wstring(local_appdata) + L"\\To-do\\WebView2";
                CoTaskMemFree(local_appdata);
            }

            // 异步创建环境；成功后在其回调中创建控制器（均在 UI 线程派发）
            // 注意参数顺序：(browserExecutableFolder, userDataFolder, options, handler)
            // 显式指定 EdgeWebView 运行时目录（绕过本机可能损坏的 Edge 目录），
            // 找不到时传 nullptr 交给 loader 自动查找兜底；
            // user_data（%LOCALAPPDATA%\To-do\WebView2）是用户数据目录。
            std::wstring browser_folder = FindWebView2RuntimeFolder();
            HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
                browser_folder.empty() ? nullptr : browser_folder.c_str(),
                user_data.c_str(), nullptr,
                Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                    [this](HRESULT result, ICoreWebView2Environment* env) -> HRESULT
                    {
                        if (FAILED(result) || !env)
                        {
                            ReportWebView2Error(L"环境创建", result);
                            return result;
                        }
                        // 创建控制器并嵌入父窗口
                        return env->CreateCoreWebView2Controller(
                            parent_,
                            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                                [this](HRESULT r, ICoreWebView2Controller* ctrl) -> HRESULT
                                {
                                    if (FAILED(r) || !ctrl)
                                    {
                                        ReportWebView2Error(L"控制器创建", r);
                                        return r;
                                    }
                                    // 回调参数由 WebView2 持有，返回后会被释放；
                                    // 必须自己 AddRef 才能长期保存，否则 controller_ 悬空
                                    ctrl->AddRef();
                                    controller_ = ctrl;
                                    ComPtr<ICoreWebView2> core;
                                    if (FAILED(ctrl->get_CoreWebView2(&core)))
                                    {
                                        ReportWebView2Error(L"获取核心对象", E_FAIL);
                                        return E_FAIL;
                                    }
                                    core->AddRef();
                                    webview_ = core.Get();

                                    // 米黄纸面背景（与页面 --bg 一致），避免加载时闪烁
                                    // COREWEBVIEW2_COLOR 字段顺序为 {A,R,G,B}：#FFF6DA
                                    COREWEBVIEW2_COLOR bg = { 255, 255, 246, 218 };
                                    ComPtr<ICoreWebView2Controller2> ctrl2;
                                    if (SUCCEEDED(ctrl->QueryInterface(IID_PPV_ARGS(&ctrl2))))
                                    {
                                        ctrl2->put_DefaultBackgroundColor(bg);
                                    }

                                    // 虚拟主机映射：https://app.todo.local/ → web_root_
                                    ComPtr<ICoreWebView2_3> core3;
                                    if (SUCCEEDED(core->QueryInterface(IID_PPV_ARGS(&core3))))
                                    {
                                        core3->SetVirtualHostNameToFolderMapping(
                                            kHostName, web_root_.c_str(),
                                            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
                                    }

                                    // 注册消息桥：页面 window.chrome.webview.postMessage 触发
                                    EventRegistrationToken msg_token{};
                                    core->add_WebMessageReceived(
                                        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                            [this](ICoreWebView2*,
                                                ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT
                                            {
                                                LPWSTR json = nullptr;
                                                if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json)
                                                {
                                                    // 回调线程不一定是 UI 线程：投递到主窗口线程处理，
                                                    // 避免 HandleWebMessage 与主线程 json/repo 操作并发导致卡死
                                                    auto* msg = new std::wstring(json);
                                                    PostMessageW(parent_, kWebMessageMsg,
                                                        reinterpret_cast<WPARAM>( msg ), 0);
                                                    CoTaskMemFree(json);
                                                }
                                                return S_OK;
                                            })
                                        .Get(),
                                        &msg_token);

                                    // 注册导航拦截：禁止在 WebView 内跳转到外部地址。
                                    // （预览里的链接不应改变当前页面；外部链接由系统浏览器打开）
                                    EventRegistrationToken nav_token{};
                                    core->add_NavigationStarting(
                                        Callback<ICoreWebView2NavigationStartingEventHandler>(
                                            [](ICoreWebView2*,
                                                ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT
                                            {
                                                LPWSTR uri = nullptr;
                                                if (SUCCEEDED(args->get_Uri(&uri)) && uri)
                                                {
                                                    std::wstring u(uri);
                                                    CoTaskMemFree(uri);
                                                    const std::wstring prefix =
                                                        std::wstring(L"https://") + kHostName;
                                                    if (u.rfind(prefix, 0) != 0)
                                                    {
                                                        args->put_Cancel(TRUE);  // 非本应用页面一律取消
                                                    }
                                                }
                                                return S_OK;
                                            })
                                        .Get(),
                                        &nav_token);

                                    // 尺寸跟随父窗口
                                    Resize(0, 0);
                                    environment_ready_ = true;
                                    if (ready_) ready_();
                                    return S_OK;
                                })
                            .Get());
                    })
                .Get());
            if (FAILED(hr))
            {
                // 环境创建失败（如未安装 WebView2 运行时），标记不可用并提示
                environment_ready_ = false;
                ReportWebView2Error(L"环境创建", hr);
            }
        }

        // 导航到虚拟主机下的页面（如 L"compact.html"）
        void Navigate(const wchar_t* page)
        {
            if (!webview_) return;
            ComPtr<ICoreWebView2> core(reinterpret_cast<ICoreWebView2*>( webview_ ));
            std::wstring url = std::wstring(L"https://") + kHostName + L"/" + page;
            core->Navigate(url.c_str());
        }

        // 向页面推送 JSON 文本
        void PostJson(const std::string& json_text)
        {
            if (!webview_) return;
            // UTF-8 → 宽字符（WebView2 API 需要 BSTR）
            int n = MultiByteToWideChar(CP_UTF8, 0, json_text.data(),
                static_cast<int>( json_text.size() ), nullptr, 0);
            std::wstring wjson(n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, json_text.data(),
                static_cast<int>( json_text.size() ), wjson.data(), n);
            ComPtr<ICoreWebView2> core(reinterpret_cast<ICoreWebView2*>( webview_ ));
            core->PostWebMessageAsJson(wjson.c_str());
        }

        // 跟随父窗口尺寸变化
        void Resize(int width, int height)
        {
            if (!controller_ || !parent_) return;
            // 防重入：put_Bounds 若触发父窗口 WM_SIZE 会形成递归 → 拖拽时卡死
            static bool in_resize = false;
            if (in_resize) return;
            RECT rc;
            GetClientRect(parent_, &rc);
            if (width > 0 && height > 0)
            {
                rc.right = width;
                rc.bottom = height;
            }
            // 节流：尺寸没变化就不重复调用 put_Bounds
            // （拖拽过程中 WM_SIZE 高频触发，每次都同步调整 WebView 会拖慢 UI 线程）
            if (bounds_.left == rc.left && bounds_.top == rc.top &&
                bounds_.right == rc.right && bounds_.bottom == rc.bottom)
            {
                return;
            }
            in_resize = true;
            ComPtr<ICoreWebView2Controller> ctrl(
                reinterpret_cast<ICoreWebView2Controller*>( controller_ ));
            ctrl->put_Bounds(rc);
            bounds_ = rc;
            in_resize = false;
        }

        // 关闭并释放 WebView2 资源（进程退出前调用）
        void Close()
        {
            // 先释放 core（webview_）再关控制器：controller->Close() 可能
            // 释放其持有的 core 引用，若此时 webview_ 未先释放会对悬空指针 Release
            if (webview_)
            {
                reinterpret_cast<ICoreWebView2*>( webview_ )->Release();
                webview_ = nullptr;
            }
            if (controller_)
            {
                ComPtr<ICoreWebView2Controller> ctrl(
                    reinterpret_cast<ICoreWebView2Controller*>( controller_ ));
                ctrl->Close();  // 关闭 WebView2 子窗口
                controller_ = nullptr;
            }
        }

    private:
        void* controller_ = nullptr;  // ICoreWebView2Controller*
        void* webview_ = nullptr;     // ICoreWebView2*
        HWND parent_ = nullptr;
        std::wstring web_root_;
        MessageHandler on_message_;
        ReadyHandler ready_;
        bool environment_ready_ = false;
        RECT bounds_ = { 0, 0, 0, 0 };  // last put_Bounds rect (Resize throttle)
    };
}