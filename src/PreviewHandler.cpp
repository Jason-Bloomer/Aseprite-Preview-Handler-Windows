#include "PreviewHandler.h"
#include <shlwapi.h>
#include <vector>

extern std::atomic<long> g_dllRefCount;

AsepritePreviewHandler::AsepritePreviewHandler() {
    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
}

AsepritePreviewHandler::~AsepritePreviewHandler() {
    ForceReleaseResources();
    SingleInstanceRegistry::Get().ReleaseIfActive(this);
    if (m_frame) { m_frame->Release(); m_frame = nullptr; }
    if (m_site)  { m_site->Release();  m_site  = nullptr; }
    g_dllRefCount.fetch_sub(1, std::memory_order_relaxed);
}

void AsepritePreviewHandler::ForceReleaseResources() noexcept {
    m_window.Destroy();
    m_doc.Clear();
    HeapCompact(GetProcessHeap(), 0);
}

IFACEMETHODIMP AsepritePreviewHandler::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IPreviewHandler)) *ppv = static_cast<IPreviewHandler*>(this);
    else if (IsEqualIID(riid, IID_IInitializeWithStream)) *ppv = static_cast<IInitializeWithStream*>(this);
    else if (IsEqualIID(riid, IID_IObjectWithSite))       *ppv = static_cast<IObjectWithSite*>(this);
    else if (IsEqualIID(riid, IID_IOleWindow))            *ppv = static_cast<IOleWindow*>(this);
    else if (IsEqualIID(riid, IID_IPreviewHandlerVisuals))*ppv = static_cast<IPreviewHandlerVisuals*>(this);
    else return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) AsepritePreviewHandler::AddRef() {
    return static_cast<ULONG>(m_refCount.fetch_add(1, std::memory_order_relaxed) + 1);
}

IFACEMETHODIMP_(ULONG) AsepritePreviewHandler::Release() {
    long c = m_refCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (c == 0) delete this;
    return static_cast<ULONG>(c);
}

IFACEMETHODIMP AsepritePreviewHandler::Initialize(IStream* pstream, DWORD) {
    if (!pstream) return E_INVALIDARG;
    SingleInstanceRegistry::Get().ClaimActive(this);
    ForceReleaseResources();

    constexpr size_t kMaxFileBytes = 256ull * 1024 * 1024;
    std::vector<uint8_t> rawBytes;
    STATSTG stat{};
    if (SUCCEEDED(pstream->Stat(&stat, STATFLAG_NONAME))) {
        if (stat.cbSize.QuadPart > kMaxFileBytes) return E_OUTOFMEMORY;
        rawBytes.reserve(static_cast<size_t>(stat.cbSize.QuadPart));
    }

    LARGE_INTEGER zero{};
    pstream->Seek(zero, STREAM_SEEK_SET, nullptr);

    uint8_t chunk[65536];
    ULONG bytesRead = 0;
    for (;;) {
        HRESULT hr = pstream->Read(chunk, sizeof(chunk), &bytesRead);
        if (FAILED(hr)) { rawBytes.clear(); rawBytes.shrink_to_fit(); return hr; }
        if (bytesRead == 0) break;
        if (rawBytes.size() + bytesRead > kMaxFileBytes) {
            rawBytes.clear(); rawBytes.shrink_to_fit(); return E_OUTOFMEMORY;
        }
        rawBytes.insert(rawBytes.end(), chunk, chunk + bytesRead);
    }

    bool ok = m_doc.Parse(rawBytes.data(), rawBytes.size());
    rawBytes.clear();
    rawBytes.shrink_to_fit();
    if (!ok) { m_doc.Clear(); return E_FAIL; }
    return S_OK;
}

IFACEMETHODIMP AsepritePreviewHandler::SetWindow(HWND hwnd, const RECT* prc) {
    if (!hwnd || !prc) return E_INVALIDARG;
    m_parentHwnd = hwnd; m_bounds = *prc;
    if (m_window.GetHwnd()) { SetParent(m_window.GetHwnd(), m_parentHwnd); m_window.Resize(m_bounds); }
    return S_OK;
}

IFACEMETHODIMP AsepritePreviewHandler::SetRect(const RECT* prc) {
    if (!prc) return E_INVALIDARG;
    m_bounds = *prc;
    if (m_window.GetHwnd()) m_window.Resize(m_bounds);
    return S_OK;
}

IFACEMETHODIMP AsepritePreviewHandler::DoPreview() {
    if (!m_parentHwnd || !m_doc.isLoaded()) return E_FAIL;
    SingleInstanceRegistry::Get().ClaimActive(this);
    m_window.SetThemeColors(m_bgColor, m_textColor);
    return m_window.Create(m_parentHwnd, m_bounds, &m_doc) ? S_OK : E_FAIL;
}

IFACEMETHODIMP AsepritePreviewHandler::Unload() {
    ForceReleaseResources();
    SingleInstanceRegistry::Get().ReleaseIfActive(this);
    return S_OK;
}

IFACEMETHODIMP AsepritePreviewHandler::SetFocus() { m_window.Focus(); return S_OK; }

IFACEMETHODIMP AsepritePreviewHandler::QueryFocus(HWND* phwnd) {
    if (!phwnd) return E_POINTER;
    *phwnd = ::GetFocus();
    return (*phwnd != nullptr) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

IFACEMETHODIMP AsepritePreviewHandler::TranslateAccelerator(MSG* pmsg) {
    return (m_frame && pmsg) ? m_frame->TranslateAccelerator(pmsg) : S_FALSE;
}

IFACEMETHODIMP AsepritePreviewHandler::SetSite(IUnknown* punkSite) {
    if (m_frame) { m_frame->Release(); m_frame = nullptr; }
    if (m_site)  { m_site->Release();  m_site  = nullptr; }
    m_site = punkSite;
    if (m_site) { m_site->AddRef(); m_site->QueryInterface(IID_PPV_ARGS(&m_frame)); }
    return S_OK;
}

IFACEMETHODIMP AsepritePreviewHandler::GetSite(REFIID riid, void** ppvSite) {
    if (!ppvSite) return E_POINTER;
    *ppvSite = nullptr;
    return m_site ? m_site->QueryInterface(riid, ppvSite) : E_FAIL;
}

IFACEMETHODIMP AsepritePreviewHandler::GetWindow(HWND* phwnd) {
    if (!phwnd) return E_POINTER;
    *phwnd = m_window.GetHwnd();
    return (*phwnd != nullptr) ? S_OK : E_FAIL;
}

IFACEMETHODIMP AsepritePreviewHandler::ContextSensitiveHelp(BOOL) { return E_NOTIMPL; }

IFACEMETHODIMP AsepritePreviewHandler::SetBackgroundColor(COLORREF color) {
    m_bgColor = color; m_window.SetThemeColors(m_bgColor, m_textColor); return S_OK;
}
IFACEMETHODIMP AsepritePreviewHandler::SetFont(const LOGFONTW*) { return S_OK; }
IFACEMETHODIMP AsepritePreviewHandler::SetTextColor(COLORREF color) {
    m_textColor = color; m_window.SetThemeColors(m_bgColor, m_textColor); return S_OK;
}
