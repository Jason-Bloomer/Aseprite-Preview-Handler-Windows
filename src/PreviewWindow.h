#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <vector>
#include "AsepriteParser.h"
#include "PreviewSettings.h"

class PreviewWindow {
public:
    PreviewWindow() = default;
    ~PreviewWindow() { Destroy(); }
    PreviewWindow(const PreviewWindow&) = delete;
    PreviewWindow& operator=(const PreviewWindow&) = delete;

    bool Create(HWND parent, const RECT& bounds, const Aseprite::Document* doc);
    void Resize(const RECT& bounds) noexcept;
    void Destroy() noexcept;
    void Focus() noexcept;
    HWND GetHwnd() const noexcept { return m_hwnd; }
    void SetThemeColors(COLORREF bg, COLORREF text) noexcept;

private:
    static constexpr UINT_PTR kAnimTimerId = 1001;
    static constexpr int kRow1Height       = 30;
    static constexpr int kRow2Height       = 30;
    static constexpr int kFooterHeight     = 34;

    enum CtrlId : int {
        IDC_PLAY_PAUSE = 2001, IDC_PREV_FRAME, IDC_NEXT_FRAME, IDC_TAG_COMBO, IDC_SPEED_COMBO, IDC_GEAR_BTN,
        IDC_SCALE_COMBO, IDC_BG_COMBO, IDC_FILTER_COMBO, IDC_FLIP_H_BTN, IDC_FLIP_V_BTN,
        IDC_PAR_BTN, IDC_GRID_BTN, IDC_LAYERS_BTN, IDC_FIT_BTN
    };

    HWND m_hwnd = nullptr;
    const Aseprite::Document* m_doc = nullptr;
    PreviewSettings m_settings{};

    HWND m_btnPlay = nullptr, m_btnPrev = nullptr, m_btnNext = nullptr;
    HWND m_cmbTag = nullptr, m_cmbSpeed = nullptr, m_btnGear = nullptr;
    HWND m_cmbScale = nullptr, m_cmbBg = nullptr, m_cmbFilter = nullptr;
    HWND m_btnFlipH = nullptr, m_btnFlipV = nullptr, m_btnPar = nullptr;
    HWND m_btnGrid = nullptr, m_btnLayers = nullptr, m_btnFit = nullptr;

    HFONT  m_uiFont = nullptr;
    HBRUSH m_toolbarBrush = nullptr;
    COLORREF m_themeBg = RGB(30, 30, 32);
    COLORREF m_themeText = RGB(230, 230, 235);

    HDC      m_memDC = nullptr;
    HBITMAP  m_dibBitmap = nullptr;
    HBITMAP  m_oldBitmap = nullptr;
    uint32_t* m_dibPixels = nullptr;
    int      m_vpWidth = 0, m_vpHeight = 0;

    std::vector<uint8_t> m_currentFrameRGBA;
    std::vector<uint8_t> m_inflateScratch;
    bool m_frameDirty = true;

    bool   m_isPlaying = true;
    int    m_activeTagIndex = -1;
    size_t m_rangeStart = 0, m_rangeEnd = 0, m_currentFrame = 0;
    int    m_pingPongDir = 1;

    bool   m_autoFit = true;
    double m_zoom = 1.0, m_panX = 0.0, m_panY = 0.0;
    bool   m_draggingPan = false, m_draggingScrub = false;
    POINT  m_lastMouse{};
    RECT   m_viewportRect{}, m_footerRect{}, m_scrubTrackRect{};

    static void ensureWindowClassRegistered() noexcept;
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void createControls();
    void layoutControls() noexcept;
    void syncControlLabels() noexcept;
    void destroyBackbuffer() noexcept;
    bool ensureBackbuffer(int w, int h) noexcept;
    void selectTag(int tagIdx) noexcept;
    void stepFrame(int delta) noexcept;
    void advanceAnimation() noexcept;
    void scheduleNextTimer() noexcept;
    UINT computeFrameDelayMs(size_t frameIdx) const noexcept;
    void updateCurrentFrameBuffer();
    void resetViewToFit() noexcept;
    void renderViewportToDIB() noexcept;
    void paintFooter(HDC hdc) noexcept;
    void invalidateViewport() noexcept;
    void scrubAtClientX(int x) noexcept;
    void handleCommand(int id, int code) noexcept;
    void handleKeyDown(WPARAM vk) noexcept;
};
