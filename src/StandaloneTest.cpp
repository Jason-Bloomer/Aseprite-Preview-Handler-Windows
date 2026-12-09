#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <fstream>
#include <iterator>
#include <vector>
#include "AsepriteParser.h"
#include "PreviewWindow.h"

HINSTANCE g_hInst = nullptr;

namespace {
Aseprite::Document g_doc;
PreviewWindow g_preview;

bool LoadAseFile(HWND host, const wchar_t* path) {
    g_preview.Destroy();
    g_doc.Clear();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    bool ok = g_doc.Parse(bytes.data(), bytes.size());
    bytes.clear(); bytes.shrink_to_fit();
    if (!ok) return false;
    RECT rc{}; GetClientRect(host, &rc);
    return g_preview.Create(host, rc, &g_doc);
}

LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE: { RECT rc{}; GetClientRect(hwnd, &rc); g_preview.Resize(rc); return 0; }
        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wParam);
            wchar_t filePath[MAX_PATH]{};
            if (DragQueryFileW(hDrop, 0, filePath, MAX_PATH) > 0) {
                LoadAseFile(hwnd, filePath); SetWindowTextW(hwnd, filePath);
            }
            DragFinish(hDrop);
            return 0;
        }
        case WM_DESTROY: g_preview.Destroy(); g_doc.Clear(); PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc); wc.lpfnWndProc = HostWndProc; wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"AsepritePreviewTestHost";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName,
        L"Aseprite Preview Test (Drag & Drop .ase/.aseprite)",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 520, 560,
        nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, nCmdShow);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 2) { LoadAseFile(hwnd, argv[1]); SetWindowTextW(hwnd, argv[1]); }
    if (argv) LocalFree(argv);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
