#include "PreviewWindow.h"
#include <windowsx.h>
#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <string>

extern HINSTANCE g_hInst;

namespace {
constexpr wchar_t kWindowClassName[] = L"AsepritePreviewPaneHostWnd";

struct SpeedOption { const wchar_t* label; double multiplier; double fixedFps; };
constexpr SpeedOption kSpeedOptions[] = {
    { L"0.1x", 0.1, 0.0 }, { L"0.25x", 0.25, 0.0 }, { L"0.5x", 0.5, 0.0 },
    { L"1x",   1.0, 0.0 }, { L"1.5x",  1.5,  0.0 }, { L"2x",   2.0, 0.0 }, { L"4x", 4.0, 0.0 },
    { L"6 FPS", 0.0, 6.0 }, { L"12 FPS", 0.0, 12.0 }, { L"24 FPS", 0.0, 24.0 },
    { L"30 FPS", 0.0, 30.0 }, { L"60 FPS", 0.0, 60.0 },
};

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

inline uint32_t PackBGRA(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) noexcept {
    return static_cast<uint32_t>(b) | (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(a) << 24);
}

inline void AlphaOverBGRA(uint32_t& dstBGRA, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) noexcept {
    if (sa == 0) return;
    if (sa == 255) { dstBGRA = PackBGRA(sr, sg, sb, 255); return; }
    uint32_t db = dstBGRA & 0xFFu, dg = (dstBGRA >> 8) & 0xFFu, dr = (dstBGRA >> 16) & 0xFFu;
    uint32_t inv = 255u - sa;
    dstBGRA = PackBGRA(
        static_cast<uint8_t>((sr * sa + dr * inv + 127u) / 255u),
        static_cast<uint8_t>((sg * sa + dg * inv + 127u) / 255u),
        static_cast<uint8_t>((sb * sa + db * inv + 127u) / 255u), 255);
}

inline void ApplyStyleFilter(uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a,
                             StyleFilter filter, bool hasOpaqueNeighbor, BackgroundMode bgMode) noexcept {
    switch (filter) {
        case StyleFilter::Normal: break;
        case StyleFilter::InvertRGB:   r = 255 - r; g = 255 - g; b = 255 - b; break;
        case StyleFilter::AlphaMask:   r = g = b = a; a = 255; break;
        case StyleFilter::InvertAlpha: a = 255 - a; break;
        case StyleFilter::Grayscale: {
            uint8_t lum = static_cast<uint8_t>((r * 54u + g * 183u + b * 19u) >> 8);
            r = g = b = lum; break;
        }
        case StyleFilter::SilhouetteWhite: r = g = b = 255; break;
        case StyleFilter::SilhouetteBlack: r = g = b = 0;   break;
        case StyleFilter::AutoOutline:
            if (a < 16 && hasOpaqueNeighbor) {
                bool lightBg = (bgMode == BackgroundMode::LightChecker || bgMode == BackgroundMode::SolidWhite || bgMode == BackgroundMode::Cyan);
                r = g = b = lightBg ? 20 : 245; a = 255;
            }
            break;
    }
}

} // namespace

void PreviewWindow::ensureWindowClassRegistered() noexcept {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = &PreviewWindow::StaticWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) registered = true;
}

bool PreviewWindow::Create(HWND parent, const RECT& bounds, const Aseprite::Document* doc) {
    Destroy();
    if (!parent || !doc || !doc->isLoaded()) return false;
    m_doc = doc;
    m_settings.Load();
    ensureWindowClassRegistered();

    m_uiFont = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    m_toolbarBrush = CreateSolidBrush(m_themeBg);

    int w = std::max<int>(1, bounds.right - bounds.left);
    int h = std::max<int>(1, bounds.bottom - bounds.top);
    m_hwnd = CreateWindowExW(0, kWindowClassName, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        bounds.left, bounds.top, w, h, parent, nullptr, g_hInst, this);
    if (!m_hwnd) { Destroy(); return false; }

    createControls();
    selectTag(-1);
    m_isPlaying = (m_doc->frames.size() > 1);
    syncControlLabels();
    layoutControls();
    resetViewToFit();
    updateCurrentFrameBuffer();
    scheduleNextTimer();
    invalidateViewport();
    return true;
}

void PreviewWindow::Resize(const RECT& bounds) noexcept {
    if (!m_hwnd) return;
    SetWindowPos(m_hwnd, nullptr, bounds.left, bounds.top,
        std::max<int>(1, bounds.right - bounds.left),
        std::max<int>(1, bounds.bottom - bounds.top), SWP_NOZORDER | SWP_NOACTIVATE);
    layoutControls();
    if (m_autoFit) resetViewToFit();
    invalidateViewport();
}

void PreviewWindow::Destroy() noexcept {
    if (m_hwnd) { KillTimer(m_hwnd, kAnimTimerId); DestroyWindow(m_hwnd); m_hwnd = nullptr; }
    m_btnPlay = m_btnPrev = m_btnNext = m_cmbTag = m_cmbSpeed = m_btnGear = nullptr;
    m_cmbScale = m_cmbBg = m_cmbFilter = nullptr;
    m_btnFlipH = m_btnFlipV = m_btnPar = m_btnGrid = m_btnLayers = m_btnFit = nullptr;
    destroyBackbuffer();
    if (m_uiFont)       { DeleteObject(m_uiFont); m_uiFont = nullptr; }
    if (m_toolbarBrush) { DeleteObject(m_toolbarBrush); m_toolbarBrush = nullptr; }
    m_currentFrameRGBA.clear(); m_currentFrameRGBA.shrink_to_fit();
    m_inflateScratch.clear();   m_inflateScratch.shrink_to_fit();
    m_doc = nullptr; m_frameDirty = true; m_draggingPan = false; m_draggingScrub = false;
}

void PreviewWindow::Focus() noexcept { if (m_hwnd) SetFocus(m_hwnd); }

void PreviewWindow::SetThemeColors(COLORREF bg, COLORREF text) noexcept {
    m_themeBg = bg; m_themeText = text;
    if (m_toolbarBrush) { DeleteObject(m_toolbarBrush); m_toolbarBrush = CreateSolidBrush(m_themeBg); }
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, TRUE);
}

void PreviewWindow::destroyBackbuffer() noexcept {
    if (m_memDC) {
        if (m_oldBitmap) { SelectObject(m_memDC, m_oldBitmap); m_oldBitmap = nullptr; }
        DeleteDC(m_memDC); m_memDC = nullptr;
    }
    if (m_dibBitmap) { DeleteObject(m_dibBitmap); m_dibBitmap = nullptr; }
    m_dibPixels = nullptr; m_vpWidth = 0; m_vpHeight = 0;
}

bool PreviewWindow::ensureBackbuffer(int w, int h) noexcept {
    if (w <= 0 || h <= 0) return false;
    if (m_memDC && m_dibBitmap && m_vpWidth == w && m_vpHeight == h) return true;
    destroyBackbuffer();
    HDC screenDC = GetDC(m_hwnd);
    if (!screenDC) return false;
    m_memDC = CreateCompatibleDC(screenDC);
    ReleaseDC(m_hwnd, screenDC);
    if (!m_memDC) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    m_dibBitmap = CreateDIBSection(m_memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!m_dibBitmap || !bits) { destroyBackbuffer(); return false; }
    m_oldBitmap = static_cast<HBITMAP>(SelectObject(m_memDC, m_dibBitmap));
    m_dibPixels = static_cast<uint32_t*>(bits);
    m_vpWidth = w; m_vpHeight = h;
    return true;
}

void PreviewWindow::createControls() {
    auto makeBtn = [&](const wchar_t* text, int id) -> HWND {
        HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 28, 22, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hInst, nullptr);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);
        return h;
    };
    auto makeCombo = [&](int id) -> HWND {
        HWND h = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 100, 220, m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hInst, nullptr);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(m_uiFont), FALSE);
        return h;
    };

    m_btnPlay  = makeBtn(L"||", IDC_PLAY_PAUSE);
    m_btnPrev  = makeBtn(L"<",  IDC_PREV_FRAME);
    m_btnNext  = makeBtn(L">",  IDC_NEXT_FRAME);
    m_cmbTag   = makeCombo(IDC_TAG_COMBO);
    m_cmbSpeed = makeCombo(IDC_SPEED_COMBO);
    m_btnGear  = makeBtn(L"View", IDC_GEAR_BTN);

    wchar_t buf[128];
    swprintf_s(buf, L"All (%zu)", m_doc ? m_doc->frames.size() : 0);
    SendMessageW(m_cmbTag, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
    if (m_doc) {
        for (const auto& t : m_doc->tags) {
            const wchar_t* dirSym = (t.direction == Aseprite::LoopDirection::Reverse) ? L" [Rev]"
                                  : (t.direction == Aseprite::LoopDirection::PingPong) ? L" [PP]"
                                  : (t.direction == Aseprite::LoopDirection::PingPongReverse) ? L" [PPR]" : L"";
            std::wstring label = Utf8ToWide(t.name);
            if (label.empty()) label = L"(unnamed)";
            swprintf_s(buf, L"%s (%u-%u)%s", label.c_str(), t.fromFrame + 1, t.toFrame + 1, dirSym);
            SendMessageW(m_cmbTag, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
        }
    }
    SendMessageW(m_cmbTag, CB_SETCURSEL, 0, 0);

    for (const auto& opt : kSpeedOptions) SendMessageW(m_cmbSpeed, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(opt.label));
    SendMessageW(m_cmbSpeed, CB_SETCURSEL, m_settings.speedPresetIndex, 0);

    m_cmbScale  = makeCombo(IDC_SCALE_COMBO);
    m_cmbBg     = makeCombo(IDC_BG_COMBO);
    m_cmbFilter = makeCombo(IDC_FILTER_COMBO);
    m_btnFlipH  = makeBtn(L"H",   IDC_FLIP_H_BTN);
    m_btnFlipV  = makeBtn(L"V",   IDC_FLIP_V_BTN);
    m_btnPar    = makeBtn(L"PAR", IDC_PAR_BTN);
    m_btnGrid   = makeBtn(L"Grid",IDC_GRID_BTN);
    m_btnLayers = makeBtn(L"Vis", IDC_LAYERS_BTN);
    m_btnFit    = makeBtn(L"Fit", IDC_FIT_BTN);

    const wchar_t* scaleNames[] = { L"Nearest", L"Integer", L"Bilinear" };
    for (auto* n : scaleNames) SendMessageW(m_cmbScale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n));
    SendMessageW(m_cmbScale, CB_SETCURSEL, static_cast<WPARAM>(m_settings.scaleMode), 0);

    const wchar_t* bgNames[] = { L"Dark Check", L"Light Check", L"Black", L"White", L"Mid Gray", L"Magenta", L"Cyan" };
    for (auto* n : bgNames) SendMessageW(m_cmbBg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n));
    SendMessageW(m_cmbBg, CB_SETCURSEL, static_cast<WPARAM>(m_settings.backgroundMode), 0);

    const wchar_t* filterNames[] = { L"Normal", L"Invert RGB", L"Alpha Mask", L"Invert Alpha", L"Grayscale", L"Silh White", L"Silh Black", L"Auto Outline" };
    for (auto* n : filterNames) SendMessageW(m_cmbFilter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n));
    SendMessageW(m_cmbFilter, CB_SETCURSEL, static_cast<WPARAM>(m_settings.styleFilter), 0);
}

void PreviewWindow::syncControlLabels() noexcept {
    if (m_btnPlay)   SetWindowTextW(m_btnPlay, m_isPlaying ? L"||" : L">");
    if (m_btnGear)   SetWindowTextW(m_btnGear, m_settings.toolbarExpanded ? L"View-" : L"View+");
    if (m_btnFlipH)  SetWindowTextW(m_btnFlipH, m_settings.flipH ? L"[H]" : L"H");
    if (m_btnFlipV)  SetWindowTextW(m_btnFlipV, m_settings.flipV ? L"[V]" : L"V");
    if (m_btnPar)    SetWindowTextW(m_btnPar, m_settings.usePixelAspect ? L"[PAR]" : L"1:1");
    if (m_btnGrid)   SetWindowTextW(m_btnGrid, m_settings.showPixelGrid ? L"[Grid]" : L"Grid");
    if (m_btnLayers) SetWindowTextW(m_btnLayers, m_settings.showHiddenLayers ? L"AllLyr" : L"VisLyr");
}

void PreviewWindow::layoutControls() noexcept {
    if (!m_hwnd) return;
    RECT rc{}; GetClientRect(m_hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    constexpr int pad = 4, btnH = 22;
    int y1 = 4, x = pad;
    auto place = [&](HWND ctrl, int cw, int y, int ch = 22) {
        if (!ctrl) return;
        MoveWindow(ctrl, x, y, cw, ch, TRUE);
        x += cw + pad;
    };

    place(m_btnPlay, 26, y1); place(m_btnPrev, 22, y1); place(m_btnNext, 22, y1);
    int tagW = std::clamp(w - x - (66 + pad + 48 + pad), 68, 220);
    place(m_cmbTag, tagW, y1, 220); place(m_cmbSpeed, 66, y1, 220); place(m_btnGear, 48, y1);

    int showRow2 = m_settings.toolbarExpanded ? SW_SHOW : SW_HIDE;
    HWND row2[] = { m_cmbScale, m_cmbBg, m_cmbFilter, m_btnFlipH, m_btnFlipV, m_btnPar, m_btnGrid, m_btnLayers, m_btnFit };
    for (HWND c : row2) if (c) ShowWindow(c, showRow2);

    int topBarH = kRow1Height;
    if (m_settings.toolbarExpanded) {
        int y2 = kRow1Height + 2; x = pad;
        place(m_cmbScale, 72, y2, 200); place(m_cmbBg, 86, y2, 200); place(m_cmbFilter, 92, y2, 200);
        place(m_btnFlipH, 28, y2); place(m_btnFlipV, 28, y2); place(m_btnPar, 40, y2);
        place(m_btnGrid, 42, y2); place(m_btnLayers, 48, y2); place(m_btnFit, 30, y2);
        topBarH += kRow2Height;
    }

    m_viewportRect   = { 0, topBarH, w, std::max<int>(topBarH, h - kFooterHeight) };
    m_footerRect     = { 0, m_viewportRect.bottom, w, h };
    m_scrubTrackRect = { 8, m_footerRect.top + 5, std::max<int>(16, w - 8), m_footerRect.top + 15 };
}

void PreviewWindow::selectTag(int tagIdx) noexcept {
    if (!m_doc || m_doc->frames.empty()) return;
    if (tagIdx >= 0 && static_cast<size_t>(tagIdx) < m_doc->tags.size()) {
        m_activeTagIndex = tagIdx;
        const auto& t = m_doc->tags[tagIdx];
        m_rangeStart = std::min<size_t>(t.fromFrame, m_doc->frames.size() - 1);
        m_rangeEnd   = std::min<size_t>(t.toFrame,   m_doc->frames.size() - 1);
        if (m_rangeEnd < m_rangeStart) std::swap(m_rangeStart, m_rangeEnd);
        if (t.direction == Aseprite::LoopDirection::Reverse || t.direction == Aseprite::LoopDirection::PingPongReverse) {
            m_currentFrame = m_rangeEnd; m_pingPongDir = -1;
        } else {
            m_currentFrame = m_rangeStart; m_pingPongDir = 1;
        }
    } else {
        m_activeTagIndex = -1; m_rangeStart = 0; m_rangeEnd = m_doc->frames.size() - 1;
        m_currentFrame = 0; m_pingPongDir = 1;
    }
    m_frameDirty = true;
}

void PreviewWindow::stepFrame(int delta) noexcept {
    if (!m_doc || m_rangeEnd < m_rangeStart) return;
    size_t span = (m_rangeEnd - m_rangeStart) + 1;
    size_t rel = (m_currentFrame >= m_rangeStart && m_currentFrame <= m_rangeEnd) ? (m_currentFrame - m_rangeStart) : 0;
    int next = static_cast<int>(rel) + delta;
    while (next < 0) next += static_cast<int>(span);
    m_currentFrame = m_rangeStart + static_cast<size_t>(next % static_cast<int>(span));
    m_frameDirty = true;
    updateCurrentFrameBuffer();
    invalidateViewport();
}

void PreviewWindow::advanceAnimation() noexcept {
    if (!m_doc || m_rangeEnd <= m_rangeStart) return;
    Aseprite::LoopDirection dir = (m_activeTagIndex >= 0 && static_cast<size_t>(m_activeTagIndex) < m_doc->tags.size())
        ? m_doc->tags[m_activeTagIndex].direction : Aseprite::LoopDirection::Forward;

    if (dir == Aseprite::LoopDirection::Forward) {
        m_currentFrame = (m_currentFrame >= m_rangeEnd) ? m_rangeStart : (m_currentFrame + 1);
    } else if (dir == Aseprite::LoopDirection::Reverse) {
        m_currentFrame = (m_currentFrame <= m_rangeStart) ? m_rangeEnd : (m_currentFrame - 1);
    } else {
        if (m_pingPongDir > 0) {
            if (m_currentFrame >= m_rangeEnd) { m_pingPongDir = -1; if (m_currentFrame > m_rangeStart) --m_currentFrame; }
            else ++m_currentFrame;
        } else {
            if (m_currentFrame <= m_rangeStart) { m_pingPongDir = 1; if (m_currentFrame < m_rangeEnd) ++m_currentFrame; }
            else --m_currentFrame;
        }
    }
    m_frameDirty = true;
    updateCurrentFrameBuffer();
    invalidateViewport();
}

UINT PreviewWindow::computeFrameDelayMs(size_t frameIdx) const noexcept {
    const auto& opt = kSpeedOptions[std::clamp(m_settings.speedPresetIndex, 0, static_cast<int>(std::size(kSpeedOptions)) - 1)];
    if (opt.fixedFps > 0.0) return std::max<UINT>(10u, static_cast<UINT>(std::lround(1000.0 / opt.fixedFps)));
    uint16_t rawMs = (m_doc && frameIdx < m_doc->frames.size()) ? m_doc->frames[frameIdx].durationMs : 100;
    if (rawMs == 0) rawMs = 100;
    return std::max<UINT>(10u, static_cast<UINT>(std::lround(rawMs / std::max(0.05, opt.multiplier))));
}

void PreviewWindow::scheduleNextTimer() noexcept {
    if (!m_hwnd) return;
    KillTimer(m_hwnd, kAnimTimerId);
    if (m_isPlaying && m_doc && m_rangeEnd > m_rangeStart) SetTimer(m_hwnd, kAnimTimerId, computeFrameDelayMs(m_currentFrame), nullptr);
}

void PreviewWindow::updateCurrentFrameBuffer() {
    if (!m_doc || !m_frameDirty) return;
    m_doc->CompositeFrame(m_currentFrame, m_settings.showHiddenLayers, m_currentFrameRGBA, m_inflateScratch);
    m_frameDirty = false;
}

void PreviewWindow::resetViewToFit() noexcept {
    if (!m_doc || !m_doc->isLoaded()) return;
    int vpW = std::max<int>(1, m_viewportRect.right - m_viewportRect.left);
    int vpH = std::max<int>(1, m_viewportRect.bottom - m_viewportRect.top);
    double parX = m_settings.usePixelAspect ? m_doc->pixelWidth : 1.0;
    double parY = m_settings.usePixelAspect ? m_doc->pixelHeight : 1.0;
    double fitZoom = std::min(std::max<double>(16.0, vpW - 24.0) / (m_doc->width * parX),
                              std::max<double>(16.0, vpH - 24.0) / (m_doc->height * parY));
    if (m_settings.scaleMode == ScaleMode::Integer && fitZoom >= 1.0) fitZoom = std::floor(fitZoom);
    m_zoom = std::clamp(fitZoom, 0.05, 64.0);
    m_panX = 0.0; m_panY = 0.0; m_autoFit = true;
}

void PreviewWindow::invalidateViewport() noexcept {
    if (m_hwnd) { InvalidateRect(m_hwnd, &m_viewportRect, FALSE); InvalidateRect(m_hwnd, &m_footerRect, FALSE); }
}

void PreviewWindow::renderViewportToDIB() noexcept {
    int vpW = m_viewportRect.right - m_viewportRect.left;
    int vpH = m_viewportRect.bottom - m_viewportRect.top;
    if (vpW <= 0 || vpH <= 0 || !ensureBackbuffer(vpW, vpH)) return;

    uint32_t cA = PackBGRA(34, 34, 38), cB = PackBGRA(48, 48, 54);
    bool isChecker = false;
    switch (m_settings.backgroundMode) {
        case BackgroundMode::DarkChecker:  isChecker = true; break;
        case BackgroundMode::LightChecker: cA = PackBGRA(204, 204, 204); cB = PackBGRA(238, 238, 238); isChecker = true; break;
        case BackgroundMode::SolidBlack:   cA = PackBGRA(0, 0, 0); break;
        case BackgroundMode::SolidWhite:   cA = PackBGRA(255, 255, 255); break;
        case BackgroundMode::MidGray:      cA = PackBGRA(128, 128, 128); break;
        case BackgroundMode::Magenta:      cA = PackBGRA(255, 0, 255); break;
        case BackgroundMode::Cyan:         cA = PackBGRA(0, 255, 255); break;
    }

    if (isChecker) {
        for (int y = 0; y < vpH; ++y) {
            uint32_t* row = m_dibPixels + static_cast<size_t>(y) * vpW;
            int cy = (y >> 3) & 1;
            for (int x = 0; x < vpW; ++x) row[x] = (((x >> 3) & 1) ^ cy) ? cB : cA;
        }
    } else {
        std::fill_n(m_dibPixels, static_cast<size_t>(vpW) * vpH, cA);
    }

    if (!m_doc || !m_doc->isLoaded() || m_currentFrameRGBA.empty()) return;

    const int sw = m_doc->width, sh = m_doc->height;
    const double scaleX = m_zoom * (m_settings.usePixelAspect ? m_doc->pixelWidth : 1.0);
    const double scaleY = m_zoom * (m_settings.usePixelAspect ? m_doc->pixelHeight : 1.0);
    const double dstW = sw * scaleX, dstH = sh * scaleY;
    const double originX = (vpW - dstW) * 0.5 + m_panX;
    const double originY = (vpH - dstH) * 0.5 + m_panY;

    const int x0 = std::max<int>(0, static_cast<int>(std::floor(originX)));
    const int y0 = std::max<int>(0, static_cast<int>(std::floor(originY)));
    const int x1 = std::min<int>(vpW, static_cast<int>(std::ceil(originX + dstW)));
    const int y1 = std::min<int>(vpH, static_cast<int>(std::ceil(originY + dstH)));

    const uint8_t* src = m_currentFrameRGBA.data();
    const bool bilinear = (m_settings.scaleMode == ScaleMode::Bilinear);
    const StyleFilter filter = m_settings.styleFilter;

    auto sampleAt = [&](int ix, int iy, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) noexcept {
        ix = std::clamp(ix, 0, sw - 1); iy = std::clamp(iy, 0, sh - 1);
        const uint8_t* p = src + (static_cast<size_t>(iy) * sw + ix) * 4u;
        r = p[0]; g = p[1]; b = p[2]; a = p[3];
    };
    auto hasOpaqueNeighbor = [&](int ix, int iy) noexcept -> bool {
        const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
        for (int k = 0; k < 4; ++k) {
            int nx = ix + dx[k], ny = iy + dy[k];
            if (nx >= 0 && nx < sw && ny >= 0 && ny < sh && src[(static_cast<size_t>(ny) * sw + nx) * 4u + 3u] >= 16) return true;
        }
        return false;
    };

    const double invSX = 1.0 / scaleX, invSY = 1.0 / scaleY;
    for (int py = y0; py < y1; ++py) {
        double fy = (py + 0.5 - originY) * invSY;
        if (fy < 0.0 || fy >= sh) continue;
        if (m_settings.flipV) fy = sh - fy;
        uint32_t* dstRow = m_dibPixels + static_cast<size_t>(py) * vpW;

        for (int px = x0; px < x1; ++px) {
            double fx = (px + 0.5 - originX) * invSX;
            if (fx < 0.0 || fx >= sw) continue;
            if (m_settings.flipH) fx = sw - fx;

            uint8_t r = 0, g = 0, b = 0, a = 0;
            int ix = std::clamp(static_cast<int>(std::floor(fx)), 0, sw - 1);
            int iy = std::clamp(static_cast<int>(std::floor(fy)), 0, sh - 1);

            if (!bilinear) {
                sampleAt(ix, iy, r, g, b, a);
            } else {
                double sx = fx - 0.5, sy = fy - 0.5;
                int xA = static_cast<int>(std::floor(sx)), yA = static_cast<int>(std::floor(sy));
                double tx = sx - xA, ty = sy - yA;
                uint8_t r00,g00,b00,a00, r10,g10,b10,a10, r01,g01,b01,a01, r11,g11,b11,a11;
                sampleAt(xA, yA, r00, g00, b00, a00); sampleAt(xA + 1, yA, r10, g10, b10, a10);
                sampleAt(xA, yA + 1, r01, g01, b01, a01); sampleAt(xA + 1, yA + 1, r11, g11, b11, a11);
                double w00 = (1 - tx) * (1 - ty), w10 = tx * (1 - ty), w01 = (1 - tx) * ty, w11 = tx * ty;
                double fa = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
                if (fa > 0.5) {
                    r = static_cast<uint8_t>(std::clamp((r00*a00*w00 + r10*a10*w10 + r01*a01*w01 + r11*a11*w11) / fa + 0.5, 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp((g00*a00*w00 + g10*a10*w10 + g01*a01*w01 + g11*a11*w11) / fa + 0.5, 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp((b00*a00*w00 + b10*a10*w10 + b01*a01*w01 + b11*a11*w11) / fa + 0.5, 0.0, 255.0));
                    a = static_cast<uint8_t>(std::clamp(fa + 0.5, 0.0, 255.0));
                }
            }

            if (filter != StyleFilter::Normal) {
                bool nb = (filter == StyleFilter::AutoOutline && a < 16) ? hasOpaqueNeighbor(ix, iy) : false;
                ApplyStyleFilter(r, g, b, a, filter, nb, m_settings.backgroundMode);
            }
            AlphaOverBGRA(dstRow[px], r, g, b, a);
        }
    }

    if (m_settings.showPixelGrid && scaleX >= 4.0 && scaleY >= 4.0) {
        for (int gx = 0; gx <= sw; ++gx) {
            int sx = static_cast<int>(std::lround(originX + gx * scaleX));
            if (sx < 0 || sx >= vpW) continue;
            for (int py = y0; py < y1; ++py) AlphaOverBGRA(m_dibPixels[static_cast<size_t>(py) * vpW + sx], 180, 180, 180, 70);
        }
        for (int gy = 0; gy <= sh; ++gy) {
            int sy = static_cast<int>(std::lround(originY + gy * scaleY));
            if (sy < 0 || sy >= vpH) continue;
            uint32_t* row = m_dibPixels + static_cast<size_t>(sy) * vpW;
            for (int px = x0; px < x1; ++px) AlphaOverBGRA(row[px], 180, 180, 180, 70);
        }
    }

    if (m_settings.showBounds) {
        int bx0 = static_cast<int>(std::floor(originX)) - 1, by0 = static_cast<int>(std::floor(originY)) - 1;
        int bx1 = static_cast<int>(std::ceil(originX + dstW)), by1 = static_cast<int>(std::ceil(originY + dstH));
        auto plot = [&](int x, int y) { if (x >= 0 && x < vpW && y >= 0 && y < vpH) AlphaOverBGRA(m_dibPixels[static_cast<size_t>(y) * vpW + x], 140, 140, 150, 140); };
        for (int x = bx0; x <= bx1; ++x) { plot(x, by0); plot(x, by1); }
        for (int y = by0; y <= by1; ++y) { plot(bx0, y); plot(bx1, y); }
    }
}

void PreviewWindow::paintFooter(HDC hdc) noexcept {
    FillRect(hdc, &m_footerRect, m_toolbarBrush);
    HBRUSH trackBg = CreateSolidBrush(RGB(65, 65, 72));
    FillRect(hdc, &m_scrubTrackRect, trackBg); DeleteObject(trackBg);

    if (m_doc && m_doc->isLoaded()) {
        double frac = (m_rangeEnd > m_rangeStart)
            ? std::clamp(static_cast<double>(m_currentFrame - m_rangeStart) / (m_rangeEnd - m_rangeStart), 0.0, 1.0) : 1.0;
        int trackW = std::max<int>(1, m_scrubTrackRect.right - m_scrubTrackRect.left);
        RECT fillRect = { m_scrubTrackRect.left, m_scrubTrackRect.top, m_scrubTrackRect.left + static_cast<int>(std::lround(frac * trackW)), m_scrubTrackRect.bottom };
        HBRUSH fillBr = CreateSolidBrush(RGB(86, 156, 214));
        FillRect(hdc, &fillRect, fillBr); DeleteObject(fillBr);

        HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, m_uiFont));
        SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, m_themeText);
        uint16_t rawMs = (m_currentFrame < m_doc->frames.size()) ? m_doc->frames[m_currentFrame].durationMs : 100;
        wchar_t status[160];
        swprintf_s(status, L"%ux%u  |  %ubpp  |  Frame %zu/%zu (%ums)  |  %d%%",
            m_doc->width, m_doc->height, m_doc->colorDepth, m_currentFrame + 1, m_doc->frames.size(), rawMs,
            static_cast<int>(std::lround(m_zoom * 100.0)));
        RECT txtRect = { 8, m_scrubTrackRect.bottom + 2, m_footerRect.right - 8, m_footerRect.bottom - 2 };
        DrawTextW(hdc, status, -1, &txtRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(hdc, oldFont);
    }
}

void PreviewWindow::scrubAtClientX(int x) noexcept {
    if (!m_doc || m_rangeEnd <= m_rangeStart) return;
    int trackW = std::max<int>(1, m_scrubTrackRect.right - m_scrubTrackRect.left);
    double frac = std::clamp(static_cast<double>(x - m_scrubTrackRect.left) / trackW, 0.0, 1.0);
    size_t target = m_rangeStart + static_cast<size_t>(std::lround(frac * (m_rangeEnd - m_rangeStart)));
    if (target != m_currentFrame) { m_currentFrame = target; m_frameDirty = true; updateCurrentFrameBuffer(); invalidateViewport(); }
}

void PreviewWindow::handleCommand(int id, int code) noexcept {
    bool save = false;
    switch (id) {
        case IDC_PLAY_PAUSE: m_isPlaying = !m_isPlaying; syncControlLabels(); scheduleNextTimer(); break;
        case IDC_PREV_FRAME: m_isPlaying = false; syncControlLabels(); scheduleNextTimer(); stepFrame(-1); break;
        case IDC_NEXT_FRAME: m_isPlaying = false; syncControlLabels(); scheduleNextTimer(); stepFrame(1); break;
        case IDC_TAG_COMBO:
            if (code == CBN_SELCHANGE) {
                selectTag(static_cast<int>(SendMessageW(m_cmbTag, CB_GETCURSEL, 0, 0)) - 1);
                updateCurrentFrameBuffer(); scheduleNextTimer(); invalidateViewport();
            } break;
        case IDC_SPEED_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(m_cmbSpeed, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < static_cast<int>(std::size(kSpeedOptions))) { m_settings.speedPresetIndex = sel; scheduleNextTimer(); save = true; }
            } break;
        case IDC_GEAR_BTN:
            m_settings.toolbarExpanded = !m_settings.toolbarExpanded; syncControlLabels(); layoutControls();
            if (m_autoFit) resetViewToFit(); InvalidateRect(m_hwnd, nullptr, TRUE); save = true; break;
        case IDC_SCALE_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(m_cmbScale, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel <= 2) { m_settings.scaleMode = static_cast<ScaleMode>(sel); if (m_autoFit) resetViewToFit(); invalidateViewport(); save = true; }
            } break;
        case IDC_BG_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(m_cmbBg, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel <= 6) { m_settings.backgroundMode = static_cast<BackgroundMode>(sel); invalidateViewport(); save = true; }
            } break;
        case IDC_FILTER_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(m_cmbFilter, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel <= 7) { m_settings.styleFilter = static_cast<StyleFilter>(sel); invalidateViewport(); save = true; }
            } break;
        case IDC_FLIP_H_BTN:  m_settings.flipH = !m_settings.flipH; syncControlLabels(); invalidateViewport(); save = true; break;
        case IDC_FLIP_V_BTN:  m_settings.flipV = !m_settings.flipV; syncControlLabels(); invalidateViewport(); save = true; break;
        case IDC_PAR_BTN:     m_settings.usePixelAspect = !m_settings.usePixelAspect; syncControlLabels(); if (m_autoFit) resetViewToFit(); invalidateViewport(); save = true; break;
        case IDC_GRID_BTN:    m_settings.showPixelGrid = !m_settings.showPixelGrid; syncControlLabels(); invalidateViewport(); save = true; break;
        case IDC_LAYERS_BTN:  m_settings.showHiddenLayers = !m_settings.showHiddenLayers; m_frameDirty = true; updateCurrentFrameBuffer(); syncControlLabels(); invalidateViewport(); save = true; break;
        case IDC_FIT_BTN:     resetViewToFit(); invalidateViewport(); break;
        default: break;
    }
    if (save) m_settings.Save();
}

void PreviewWindow::handleKeyDown(WPARAM vk) noexcept {
    switch (vk) {
        case VK_SPACE: handleCommand(IDC_PLAY_PAUSE, BN_CLICKED); break;
        case VK_LEFT:  handleCommand(IDC_PREV_FRAME, BN_CLICKED); break;
        case VK_RIGHT: handleCommand(IDC_NEXT_FRAME, BN_CLICKED); break;
        case 'R':      handleCommand(IDC_FIT_BTN, BN_CLICKED); break;
        case 'G':      handleCommand(IDC_GRID_BTN, BN_CLICKED); break;
        case 'H':      handleCommand(IDC_FLIP_H_BTN, BN_CLICKED); break;
        case 'V':      handleCommand(IDC_FLIP_V_BTN, BN_CLICKED); break;
        case 'I':
            m_settings.styleFilter = (m_settings.styleFilter == StyleFilter::InvertRGB) ? StyleFilter::Normal : StyleFilter::InvertRGB;
            SendMessageW(m_cmbFilter, CB_SETCURSEL, static_cast<WPARAM>(m_settings.styleFilter), 0);
            m_settings.Save(); invalidateViewport(); break;
        case 'B': {
            uint32_t nextBg = (static_cast<uint32_t>(m_settings.backgroundMode) + 1u) % 7u;
            m_settings.backgroundMode = static_cast<BackgroundMode>(nextBg);
            SendMessageW(m_cmbBg, CB_SETCURSEL, static_cast<WPARAM>(nextBg), 0);
            m_settings.Save(); invalidateViewport(); break;
        }
        default: break;
    }
}

LRESULT CALLBACK PreviewWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PreviewWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        self = static_cast<PreviewWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<PreviewWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->WndProc(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT PreviewWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT topBar = { 0, 0, m_viewportRect.right, m_viewportRect.top };
            FillRect(reinterpret_cast<HDC>(wParam), &topBar, m_toolbarBrush);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{}; HDC hdc = BeginPaint(m_hwnd, &ps);
            RECT topBar = { 0, 0, m_viewportRect.right, m_viewportRect.top };
            FillRect(hdc, &topBar, m_toolbarBrush);
            renderViewportToDIB();
            if (m_memDC && m_vpWidth > 0 && m_vpHeight > 0)
                BitBlt(hdc, m_viewportRect.left, m_viewportRect.top, m_vpWidth, m_vpHeight, m_memDC, 0, 0, SRCCOPY);
            paintFooter(hdc);
            EndPaint(m_hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kAnimTimerId) { advanceAnimation(); scheduleNextTimer(); }
            return 0;
        case WM_COMMAND: handleCommand(LOWORD(wParam), HIWORD(wParam)); return 0;
        case WM_KEYDOWN: handleKeyDown(wParam); return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }; ScreenToClient(m_hwnd, &pt);
            if (PtInRect(&m_viewportRect, pt)) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                double oldZoom = m_zoom;
                if (m_settings.scaleMode == ScaleMode::Integer) {
                    if (delta > 0) m_zoom = (m_zoom < 1.0) ? 1.0 : std::min(64.0, std::floor(m_zoom) + 1.0);
                    else m_zoom = (m_zoom > 1.0) ? std::max(1.0, std::floor(m_zoom) - 1.0) : std::max(0.1, m_zoom * 0.8);
                } else {
                    m_zoom = std::clamp(m_zoom * ((delta > 0) ? 1.25 : 0.8), 0.05, 64.0);
                }
                double vpCx = (m_viewportRect.left + m_viewportRect.right) * 0.5;
                double vpCy = (m_viewportRect.top + m_viewportRect.bottom) * 0.5;
                double ratio = m_zoom / oldZoom;
                m_panX -= (pt.x - vpCx - m_panX) * (ratio - 1.0);
                m_panY -= (pt.y - vpCy - m_panY) * (ratio - 1.0);
                m_autoFit = false; invalidateViewport();
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(m_hwnd);
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (PtInRect(&m_footerRect, pt)) {
                m_draggingScrub = true; m_isPlaying = false; syncControlLabels(); scheduleNextTimer();
                SetCapture(m_hwnd); scrubAtClientX(pt.x);
            } else if (PtInRect(&m_viewportRect, pt)) {
                m_draggingPan = true; m_lastMouse = pt; SetCapture(m_hwnd);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (m_draggingScrub) scrubAtClientX(pt.x);
            else if (m_draggingPan) {
                m_panX += (pt.x - m_lastMouse.x); m_panY += (pt.y - m_lastMouse.y);
                m_lastMouse = pt; m_autoFit = false; invalidateViewport();
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (m_draggingPan || m_draggingScrub) { m_draggingPan = m_draggingScrub = false; ReleaseCapture(); }
            return 0;
        case WM_LBUTTONDBLCLK: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (PtInRect(&m_viewportRect, pt)) { resetViewToFit(); invalidateViewport(); }
            return 0;
        }
        default: return DefWindowProcW(m_hwnd, msg, wParam, lParam);
    }
}
