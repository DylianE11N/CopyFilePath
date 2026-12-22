#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <string>
static const CLSID cls = {0xe1d2a05c,0x09cc,0x4922,{0x9c,0x63,0x55,0xb4,0x27,0x7a,0x89,0x51}};
int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    std::wstring root = argv[1], file = root + L"\\README.md", dir = root + L"\\dist";
    PIDLIST_ABSOLUTE parent = nullptr, a = nullptr, b = nullptr;
    if (FAILED(SHParseDisplayName(root.c_str(), nullptr, &parent, 0, nullptr)) ||
        FAILED(SHParseDisplayName(file.c_str(), nullptr, &a, 0, nullptr)) ||
        FAILED(SHParseDisplayName(dir.c_str(), nullptr, &b, 0, nullptr))) return 2;
    PCUITEMID_CHILD children[] = { ILFindLastID(a), ILFindLastID(b) };
    IDataObject* data = nullptr;
    if (FAILED(SHCreateDataObject(parent, 2, children, nullptr, IID_PPV_ARGS(&data)))) return 3;
    HMODULE lib = LoadLibraryW((dir + L"\\CopyFilePath.dll").c_str()); if (!lib) return 4;
    typedef HRESULT (STDAPICALLTYPE *GetClass)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<GetClass>(GetProcAddress(lib, "DllGetClassObject")); if (!get) return 5;
    IClassFactory* factory = nullptr; IShellExtInit* init = nullptr; IContextMenu* menu = nullptr;
    if (FAILED(get(cls, IID_PPV_ARGS(&factory))) || FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&init))) ||
        FAILED(init->Initialize(nullptr, data, nullptr)) || FAILED(init->QueryInterface(IID_PPV_ARGS(&menu)))) return 6;
    HMENU popup = CreatePopupMenu(); HRESULT hr = menu->QueryContextMenu(popup, 0, 1, 10, 0);
    wchar_t title[128]{}; GetMenuStringW(popup, 1, title, 128, MF_BYCOMMAND);
    bool ok = SUCCEEDED(hr) && LOWORD(hr) == 1 && std::wstring(title) == L"复制文件路径(B)";
    DestroyMenu(popup); menu->Release(); init->Release(); factory->Release(); data->Release();
    CoTaskMemFree(parent); CoTaskMemFree(a); CoTaskMemFree(b); FreeLibrary(lib); CoUninitialize();
    if (!ok) return 7;
    puts("PASS: DLL COM activation and menu label"); return 0;
}
