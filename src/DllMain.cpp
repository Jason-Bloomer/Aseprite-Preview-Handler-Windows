#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <new>
#include <string>
#include "Guid.h"
#include "ClassFactory.h"

HINSTANCE g_hInst = nullptr;
std::atomic<long> g_dllRefCount{ 0 };

namespace {
bool SetRegSz(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const wchar_t* data) noexcept {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return false;
    DWORD bytes = static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t));
    LONG res = RegSetValueExW(hKey, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(data), bytes);
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

void DeleteRegValueSafe(HKEY root, const wchar_t* subKey, const wchar_t* valueName) noexcept {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, valueName);
        RegCloseKey(hKey);
    }
}
} // namespace

BOOL APIENTRY DllMain(HINSTANCE hInstance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInstance;
        DisableThreadLibraryCalls(hInstance);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, CLSID_AsepritePreviewHandler)) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) AsepriteClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllRegisterServer() {
    wchar_t modulePath[MAX_PATH]{};
    if (GetModuleFileNameW(g_hInst, modulePath, MAX_PATH) == 0) return HRESULT_FROM_WIN32(GetLastError());

    std::wstring clsidKey = std::wstring(L"CLSID\\") + kClsidString;
    std::wstring inprocKey = clsidKey + L"\\InprocServer32";

    if (!SetRegSz(HKEY_CLASSES_ROOT, clsidKey.c_str(), nullptr, kHandlerName)) return E_ACCESSDENIED;
    if (!SetRegSz(HKEY_CLASSES_ROOT, clsidKey.c_str(), L"DisplayName", kHandlerName)) return E_ACCESSDENIED;
    if (!SetRegSz(HKEY_CLASSES_ROOT, clsidKey.c_str(), L"AppID", kPrevHostAppId)) return E_ACCESSDENIED;
    if (!SetRegSz(HKEY_CLASSES_ROOT, inprocKey.c_str(), nullptr, modulePath)) return E_ACCESSDENIED;
    if (!SetRegSz(HKEY_CLASSES_ROOT, inprocKey.c_str(), L"ThreadingModel", L"Apartment")) return E_ACCESSDENIED;

    if (!SetRegSz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers",
                  kClsidString, kHandlerName)) return E_ACCESSDENIED;

    std::wstring aseKey = std::wstring(L".ase\\ShellEx\\") + kPreviewHandlerKey;
    std::wstring asepriteKey = std::wstring(L".aseprite\\ShellEx\\") + kPreviewHandlerKey;
    if (!SetRegSz(HKEY_CLASSES_ROOT, aseKey.c_str(), nullptr, kClsidString)) return E_ACCESSDENIED;
    if (!SetRegSz(HKEY_CLASSES_ROOT, asepriteKey.c_str(), nullptr, kClsidString)) return E_ACCESSDENIED;

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

STDAPI DllUnregisterServer() {
    std::wstring clsidKey = std::wstring(L"CLSID\\") + kClsidString;
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey.c_str());
    DeleteRegValueSafe(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers", kClsidString);

    std::wstring aseKey = std::wstring(L".ase\\ShellEx\\") + kPreviewHandlerKey;
    std::wstring asepriteKey = std::wstring(L".aseprite\\ShellEx\\") + kPreviewHandlerKey;
    RegDeleteTreeW(HKEY_CLASSES_ROOT, aseKey.c_str());
    RegDeleteTreeW(HKEY_CLASSES_ROOT, asepriteKey.c_str());

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}
