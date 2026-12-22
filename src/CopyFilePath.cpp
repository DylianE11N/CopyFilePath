#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <strsafe.h>
#include <atomic>
#include <new>
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>

// {E1D2A05C-09CC-4922-9C63-55B4277A8951}
static const CLSID kClass = {0xe1d2a05c,0x09cc,0x4922,{0x9c,0x63,0x55,0xb4,0x27,0x7a,0x89,0x51}};
static std::atomic<long> objects{0}, locks{0};

class Handler final : public IShellExtInit, public IContextMenu {
    std::atomic<ULONG> refs{1};
    IDataObject* data = nullptr;
public:
    Handler() { ++objects; }
    ~Handler() { if (data) data->Release(); --objects; }
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IShellExtInit) *out = static_cast<IShellExtInit*>(this);
        else if (iid == IID_IContextMenu) *out = static_cast<IContextMenu*>(this);
        else return E_NOINTERFACE;
        AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE, IDataObject* input, HKEY) override {
        if (data) { data->Release(); data = nullptr; }
        if (!input) return E_INVALIDARG;
        data = input; data->AddRef(); return S_OK;
    }
    STDMETHODIMP QueryContextMenu(HMENU menu, UINT index, UINT first, UINT last, UINT flags) override {
        if ((flags & CMF_DEFAULTONLY) || !data || first > last) return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);
        MENUITEMINFOW item{}; item.cbSize = sizeof(item); item.fMask = MIIM_STRING | MIIM_ID | MIIM_FTYPE;
        item.fType = MFT_STRING; item.wID = first; item.dwTypeData = const_cast<LPWSTR>(L"复制文件路径(B)");
        if (!InsertMenuItemW(menu, index, TRUE, &item)) return HRESULT_FROM_WIN32(GetLastError());
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 1);
    }
    STDMETHODIMP GetCommandString(UINT_PTR id, UINT flags, UINT*, LPSTR text, UINT size) override {
        if (id != 0) return E_INVALIDARG;
        if (flags == GCS_VALIDATEA || flags == GCS_VALIDATEW) return S_OK;
        if (!text || !size) return E_INVALIDARG;
        if (flags == GCS_VERBW) return StringCchCopyW(reinterpret_cast<LPWSTR>(text), size, L"CopyFilePath.Unique.E1D2A05C");
        if (flags == GCS_VERBA) return StringCchCopyA(text, size, "CopyFilePath.Unique.E1D2A05C");
        if (flags == GCS_HELPTEXTW) return StringCchCopyW(reinterpret_cast<LPWSTR>(text), size, L"复制所选文件和文件夹的完整路径");
        if (flags == GCS_HELPTEXTA) return StringCchCopyA(text, size, "Copy selected paths");
        return E_NOTIMPL;
    }
    STDMETHODIMP InvokeCommand(CMINVOKECOMMANDINFO* info) override {
        if (!info || !data) return E_INVALIDARG;
        if (HIWORD(info->lpVerb)) {
            if (lstrcmpiA(info->lpVerb, "CopyFilePath.Unique.E1D2A05C") != 0) return E_INVALIDARG;
        } else if (LOWORD(info->lpVerb) != 0) return E_INVALIDARG;
        try { return Copy(info->hwnd); } catch (const std::bad_alloc&) { return E_OUTOFMEMORY; } catch (...) { return E_FAIL; }
    }
private:
    HRESULT Copy(HWND owner) {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM medium{};
        HRESULT hr = data->GetData(&format, &medium); if (FAILED(hr)) return hr;
        struct ReleaseMedium { STGMEDIUM* p; ~ReleaseMedium() { ReleaseStgMedium(p); } } release{&medium};
        HDROP drop = static_cast<HDROP>(medium.hGlobal);
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0); if (!count) return E_FAIL;
        std::wstring paths;
        for (UINT i = 0; i < count; ++i) {
            UINT length = DragQueryFileW(drop, i, nullptr, 0); if (!length) return E_FAIL;
            std::vector<wchar_t> buf(static_cast<size_t>(length) + 1);
            if (DragQueryFileW(drop, i, buf.data(), length + 1) != length) return E_FAIL;
            if (i) paths += L"\r\n";
            paths.append(buf.data(), length);
        }
        if (paths.size() > (SIZE_MAX / sizeof(wchar_t)) - 1) return E_OUTOFMEMORY;
        SIZE_T bytes = (paths.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes); if (!memory) return E_OUTOFMEMORY;
        void* target = GlobalLock(memory); if (!target) { GlobalFree(memory); return E_OUTOFMEMORY; }
        memcpy(target, paths.c_str(), bytes); GlobalUnlock(memory);
        if (!OpenClipboard(owner)) { DWORD err = GetLastError(); GlobalFree(memory); return HRESULT_FROM_WIN32(err ? err : ERROR_GEN_FAILURE); }
        if (!EmptyClipboard()) { DWORD err = GetLastError(); CloseClipboard(); GlobalFree(memory); return HRESULT_FROM_WIN32(err ? err : ERROR_GEN_FAILURE); }
        if (!SetClipboardData(CF_UNICODETEXT, memory)) { DWORD err = GetLastError(); CloseClipboard(); GlobalFree(memory); return HRESULT_FROM_WIN32(err ? err : ERROR_GEN_FAILURE); }
        CloseClipboard(); return S_OK;
    }
};

class Factory final : public IClassFactory {
    std::atomic<ULONG> refs{1};
public:
    Factory() { ++objects; }
    ~Factory() { --objects; }
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Handler* h = new (std::nothrow) Handler(); if (!h) return E_OUTOFMEMORY;
        HRESULT hr = h->QueryInterface(iid, out); h->Release(); return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override { if (lock) ++locks; else --locks; return S_OK; }
};
extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) { if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h); return TRUE; }
extern "C" HRESULT __stdcall DllCanUnloadNow() { return objects == 0 && locks == 0 ? S_OK : S_FALSE; }
extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != kClass) return CLASS_E_CLASSNOTAVAILABLE;
    Factory* f = new (std::nothrow) Factory(); if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(iid, out); f->Release(); return hr;
}
