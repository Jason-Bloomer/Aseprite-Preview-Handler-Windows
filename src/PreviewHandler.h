#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#include <propsys.h>
#include <atomic>
#include "AsepriteParser.h"
#include "PreviewWindow.h"
#include "SingleInstanceGuard.h"

class AsepritePreviewHandler final
    : public IPreviewHandler
    , public IInitializeWithStream
    , public IObjectWithSite
    , public IOleWindow
    , public IPreviewHandlerVisuals
    , public IActivePreviewInstance
{
public:
    AsepritePreviewHandler();
    ~AsepritePreviewHandler() override;

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    IFACEMETHODIMP SetWindow(HWND hwnd, const RECT* prc) override;
    IFACEMETHODIMP SetRect(const RECT* prc) override;
    IFACEMETHODIMP DoPreview() override;
    IFACEMETHODIMP Unload() override;
    IFACEMETHODIMP SetFocus() override;
    IFACEMETHODIMP QueryFocus(HWND* phwnd) override;
    IFACEMETHODIMP TranslateAccelerator(MSG* pmsg) override;

    IFACEMETHODIMP Initialize(IStream* pstream, DWORD grfMode) override;

    IFACEMETHODIMP SetSite(IUnknown* punkSite) override;
    IFACEMETHODIMP GetSite(REFIID riid, void** ppvSite) override;

    IFACEMETHODIMP GetWindow(HWND* phwnd) override;
    IFACEMETHODIMP ContextSensitiveHelp(BOOL fEnterMode) override;

    IFACEMETHODIMP SetBackgroundColor(COLORREF color) override;
    IFACEMETHODIMP SetFont(const LOGFONTW* plf) override;
    IFACEMETHODIMP SetTextColor(COLORREF color) override;

    void ForceReleaseResources() noexcept override;

private:
    std::atomic<long> m_refCount{ 1 };
    HWND      m_parentHwnd = nullptr;
    RECT      m_bounds{};
    IUnknown* m_site = nullptr;
    IPreviewHandlerFrame* m_frame = nullptr;
    COLORREF  m_bgColor = RGB(30, 30, 32);
    COLORREF  m_textColor = RGB(230, 230, 235);
    Aseprite::Document m_doc;
    PreviewWindow      m_window;
};
