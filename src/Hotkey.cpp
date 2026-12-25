#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shellapi.h>
#include <exdisp.h>
#include <servprov.h>
#include <atomic>
#include <string>
#include <vector>
#include <new>
#include <cstdio>
#include <cstring>
#include <memory>

static const CLSID kClass = {0xe1d2a05c,0x09cc,0x4922,{0x9c,0x63,0x55,0xb4,0x27,0x7a,0x89,0x51}};
static const wchar_t kMutex[] = L"Local\\CopyFilePathHotkey.E1D2A05C.Instance";
static const wchar_t kStop[] = L"Local\\CopyFilePathHotkey.E1D2A05C.Stop";
static constexpr UINT QUERY = WM_APP + 20, COMMIT = WM_APP + 21;
static HWND workerWindow;
static HHOOK hook;
static std::atomic<unsigned> generation{0};
static std::atomic<unsigned> completedGeneration{0};
static std::atomic<int> queryResult{0};
static HANDLE queryDone;
static bool keySuppressed = false;
static bool allowInjectedForTest = false;
static IDataObject* prepared = nullptr;
static HWND preparedWindow, preparedFocus;
static unsigned preparedGeneration;
static std::wstring preparedPaths;
struct DataRelease { void operator()(IDataObject* p) const { if (p) p->Release(); } };
using DataPtr = std::unique_ptr<IDataObject, DataRelease>;

static void clearPrepared() {
    if (prepared) prepared->Release();
    prepared = nullptr; preparedPaths.clear(); preparedGeneration = 0;
}
static bool named(HWND h, const wchar_t* name) {
    wchar_t c[128]{}; return h && GetClassNameW(h, c, 128) && lstrcmpiW(c, name) == 0;
}
static bool state(HWND& top, HWND& focus) {
    top = GetForegroundWindow();
    if (!named(top, L"CabinetWClass") && !named(top, L"ExploreWClass")) return false;
    DWORD pid = 0; DWORD tid = GetWindowThreadProcessId(top, &pid);
    GUITHREADINFO g{}; g.cbSize = sizeof(g);
    if (!tid || !GetGUIThreadInfo(tid, &g) || !g.hwndFocus || g.hwndActive != top || g.flags) return false;
    focus = g.hwndFocus;
    if (!IsChild(top, focus) || (g.hwndCaret && IsWindowVisible(g.hwndCaret))) return false;
    if (named(focus, L"Edit") || named(focus, L"RichEdit20W") || named(focus, L"Windows.UI.Core.CoreWindow")) return false;
    HWND h = focus;
    while (h && h != top && !named(h, L"SHELLDLL_DefView")) h = GetParent(h);
    return h && h != top;
}
static bool pathsOf(IDataObject* data, std::wstring& result) {
    FORMATETC f{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL}; STGMEDIUM m{};
    if (FAILED(data->GetData(&f, &m))) return false;
    struct Guard { STGMEDIUM* p; ~Guard(){ReleaseStgMedium(p);} } guard{&m};
    HDROP drop = static_cast<HDROP>(m.hGlobal);
    UINT n = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
    if (!n) return false;
    result.clear();
    for (UINT i=0; i<n; ++i) {
        UINT len = DragQueryFileW(drop, i, nullptr, 0); if (!len) return false;
        std::vector<wchar_t> buf(static_cast<size_t>(len)+1);
        if (DragQueryFileW(drop, i, buf.data(), len+1) != len) return false;
        result.append(buf.data(), len); result.push_back(L'\0');
    }
    return true;
}
static bool copyNames(const std::wstring& paths) {
    std::wstring names;
    for (size_t pos = 0; pos < paths.size();) {
        size_t end = paths.find(L'\0', pos);
        if (end == std::wstring::npos || end == pos) return false;
        size_t slash = paths.find_last_of(L"\\/", end - 1);
        size_t start = (slash == std::wstring::npos || slash < pos) ? pos : slash + 1;
        if (start == end) return false;
        if (!names.empty()) names += L"\r\n";
        names.append(paths, start, end - start);
        pos = end + 1;
    }
    if (names.empty()) return false;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (names.size() + 1) * sizeof(wchar_t));
    if (!mem) return false;
    void* target = GlobalLock(mem);
    if (!target) { GlobalFree(mem); return false; }
    memcpy(target, names.c_str(), (names.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(mem);
    if (!OpenClipboard(nullptr)) { GlobalFree(mem); return false; }
    bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, mem);
    CloseClipboard();
    if (!ok) GlobalFree(mem);
    return ok;
}
static IDataObject* selection(HWND top) {
    IShellWindows* windows = nullptr;
    HRESULT shr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows));
    if (FAILED(shr)) return nullptr;
    IDataObject* data = nullptr;
    long count = 0; windows->get_Count(&count);
    for (long i=0; i<count && !data; ++i) {
        VARIANT index; VariantInit(&index); index.vt = VT_I4; index.lVal = i;
        IDispatch* disp = nullptr;
        if (FAILED(windows->Item(index, &disp)) || !disp) continue;
        IWebBrowserApp* browser = nullptr;
        if (SUCCEEDED(disp->QueryInterface(IID_PPV_ARGS(&browser)))) {
            SHANDLE_PTR value = 0;
            if (SUCCEEDED(browser->get_HWND(&value)) && reinterpret_cast<HWND>(value) == top) {
                IServiceProvider* provider = nullptr;
                if (SUCCEEDED(browser->QueryInterface(IID_PPV_ARGS(&provider)))) {
                    IShellBrowser* sb = nullptr;
                    if (SUCCEEDED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&sb)))) {
                        IShellView* view = nullptr;
                        if (SUCCEEDED(sb->QueryActiveShellView(&view))) {
                            view->GetItemObject(SVGIO_SELECTION, IID_PPV_ARGS(&data));
                            view->Release();
                        }
                        sb->Release();
                    }
                    provider->Release();
                }
            }
            browser->Release();
        }
        disp->Release();
    }
    windows->Release(); return data;
}
static LRESULT CALLBACK workerProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == QUERY) {
        clearPrepared();
        int answer = 0;
        try {
            answer = [&]() -> int {
                unsigned id = static_cast<unsigned>(w); HWND top = nullptr, focus = nullptr;
                if (!state(top, focus)) return 0;
                DataPtr data(selection(top)); if (!data) return 0;
                std::wstring paths; bool ok = pathsOf(data.get(), paths);
                HWND top2 = nullptr, focus2 = nullptr;
                if (!ok || generation.load() != id || !state(top2, focus2) || top != top2 || focus != focus2) return 0;
                prepared = data.release(); preparedPaths = std::move(paths); preparedWindow = top; preparedFocus = focus; preparedGeneration = id;
                return 1;
            }();
        } catch (...) { clearPrepared(); }
        queryResult.store(answer); completedGeneration.store(static_cast<unsigned>(w)); SetEvent(queryDone);
        return 0;
    }
    if (msg == COMMIT) {
        try {
            unsigned id = static_cast<unsigned>(w); HWND top = nullptr, focus = nullptr;
            if (prepared && id == preparedGeneration && generation.load() == id && state(top, focus) && top == preparedWindow && focus == preparedFocus) {
                DataPtr current(selection(top)); std::wstring paths;
                bool same = current && pathsOf(current.get(), paths) && paths == preparedPaths;
                if (same && state(top, focus) && top == preparedWindow && focus == preparedFocus) {
                    if (l) { copyNames(preparedPaths); clearPrepared(); return 0; }
                    IShellExtInit* init = nullptr;
                    if (SUCCEEDED(CoCreateInstance(kClass, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&init)))) {
                        if (SUCCEEDED(init->Initialize(nullptr, prepared, nullptr))) {
                            IContextMenu* menu = nullptr;
                            if (SUCCEEDED(init->QueryInterface(IID_PPV_ARGS(&menu)))) {
                                CMINVOKECOMMANDINFO command{}; command.cbSize = sizeof(command); command.lpVerb = MAKEINTRESOURCEA(0);
                                menu->InvokeCommand(&command); menu->Release();
                            }
                        }
                        init->Release();
                    }
                }
            }
        } catch (...) {}
        clearPrepared(); return 0;
    }
    if (msg == WM_CLOSE) { clearPrepared(); DestroyWindow(h); PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, msg, w, l);
}
static LRESULT CALLBACK keyboard(int code, WPARAM msg, LPARAM lp) {
    if (code < 0) return CallNextHookEx(hook, code, msg, lp);
    auto k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
    if (k->vkCode != 'B' || ((k->flags & LLKHF_INJECTED) && !allowInjectedForTest)) return CallNextHookEx(hook, code, msg, lp);
    if (msg == WM_KEYUP || msg == WM_SYSKEYUP) {
        if (keySuppressed) { keySuppressed = false; return 1; }
        return CallNextHookEx(hook, code, msg, lp);
    }
    if (msg != WM_KEYDOWN || keySuppressed) return keySuppressed ? 1 : CallNextHookEx(hook, code, msg, lp);
    if (!(GetAsyncKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState(VK_MENU) & 0x8000) ||
        (GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000))
        return CallNextHookEx(hook, code, msg, lp);
    bool namesOnly = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    HWND top = nullptr, focus = nullptr; if (!state(top, focus)) return CallNextHookEx(hook, code, msg, lp);
    unsigned id = ++generation;
    ResetEvent(queryDone);
    if (!PostMessageW(workerWindow, QUERY, id, 0) || WaitForSingleObject(queryDone, 80) != WAIT_OBJECT_0 || completedGeneration.load() != id || queryResult.load() != 1) {
        ++generation; return CallNextHookEx(hook, code, msg, lp);
    }
    HWND top2 = nullptr, focus2 = nullptr;
    if (!state(top2, focus2) || top2 != top || focus2 != focus) { ++generation; return CallNextHookEx(hook, code, msg, lp); }
    if (!PostMessageW(workerWindow, COMMIT, id, namesOnly ? 1 : 0)) { ++generation; return CallNextHookEx(hook, code, msg, lp); }
    keySuppressed = true; return 1;
}
static DWORD WINAPI workerThread(void* ready) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW wc{}; wc.lpfnWndProc = workerProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"CopyFilePathPrototypeWorker";
    if (SUCCEEDED(hr) && RegisterClassW(&wc)) workerWindow = CreateWindowW(wc.lpszClassName, L"", 0, 0,0,0,0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!workerWindow) std::fprintf(stderr, "worker initialization failed: hr=%08lx lastError=%lu\n", static_cast<unsigned long>(hr), GetLastError());
    SetEvent(static_cast<HANDLE>(ready));
    if (workerWindow) { MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m); }
    if (SUCCEEDED(hr)) CoUninitialize();
    return 0;
}
#ifdef COPYFILEPATH_TEST_MODE
static int probe() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    IShellWindows* windows = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows)))) { CoUninitialize(); return 2; }
    long count = 0; windows->get_Count(&count); int tested = 0, success = 0;
    for (long i=0; i<count; ++i) {
        VARIANT index; VariantInit(&index); index.vt = VT_I4; index.lVal = i; IDispatch* disp = nullptr;
        if (FAILED(windows->Item(index, &disp)) || !disp) continue;
        IWebBrowserApp* browser = nullptr;
        if (SUCCEEDED(disp->QueryInterface(IID_PPV_ARGS(&browser)))) {
            SHANDLE_PTR handle = 0;
            if (SUCCEEDED(browser->get_HWND(&handle)) && (named(reinterpret_cast<HWND>(handle), L"CabinetWClass") || named(reinterpret_cast<HWND>(handle), L"ExploreWClass"))) {
                ++tested; IDataObject* data = selection(reinterpret_cast<HWND>(handle)); std::wstring paths;
                if (data) { if (pathsOf(data, paths)) ++success; data->Release(); }
            }
            browser->Release();
        }
        disp->Release();
    }
    windows->Release(); HWND top = nullptr, focus = nullptr;
    std::printf("Explorer windows=%d; windows with filesystem selection=%d; foreground eligible=%d\n", tested, success, state(top, focus));
    CoUninitialize(); return tested ? 0 : 3;
}
#endif
static int run(int argc, wchar_t** argv) {
#ifdef COPYFILEPATH_TEST_MODE
    if (argc == 2 && lstrcmpW(argv[1], L"--probe") == 0) return probe();
    if (argc == 2 && lstrcmpW(argv[1], L"--test-hook") == 0) allowInjectedForTest = true;
    else
#endif
    if (argc == 2 && lstrcmpW(argv[1], L"--stop") == 0) {
        HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, kStop);
        if (stop) { SetEvent(stop); CloseHandle(stop); }
        return 0;
    } else if (argc != 1) return 4;
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutex);
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(mutex); return 0; }
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, kStop);
    if (!stop) { CloseHandle(mutex); return 1; }
    ResetEvent(stop);
    queryDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!queryDone) return 1;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready) return 1;
    HANDLE worker = CreateThread(nullptr, 0, workerThread, ready, 0, nullptr);
    if (!worker || WaitForSingleObject(ready, 5000) != WAIT_OBJECT_0 || !workerWindow) return 2;
    CloseHandle(ready);
    hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, GetModuleHandleW(nullptr), 0);
    if (!hook) { PostMessageW(workerWindow, WM_CLOSE, 0, 0); WaitForSingleObject(worker, 5000); CloseHandle(worker); return 3; }
    bool done = false;
    while (!done) {
        DWORD wait = MsgWaitForMultipleObjects(1, &stop, FALSE, INFINITE, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED) break;
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { done = true; break; }
            TranslateMessage(&m); DispatchMessageW(&m);
        }
    }
    UnhookWindowsHookEx(hook); PostMessageW(workerWindow, WM_CLOSE, 0, 0); WaitForSingleObject(worker, 5000); CloseHandle(worker); CloseHandle(queryDone); CloseHandle(stop); ReleaseMutex(mutex); CloseHandle(mutex); return 0;
}
#ifdef COPYFILEPATH_TEST_MODE
int wmain(int argc, wchar_t** argv) { return run(argc, argv); }
#else
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    int result = run(argc, argv); LocalFree(argv); return result;
}
#endif
