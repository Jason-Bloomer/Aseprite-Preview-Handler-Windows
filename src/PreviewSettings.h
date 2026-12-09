#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>

enum class ScaleMode : uint32_t {
    Nearest  = 0,
    Integer  = 1,
    Bilinear = 2
};

enum class BackgroundMode : uint32_t {
    DarkChecker  = 0,
    LightChecker = 1,
    SolidBlack   = 2,
    SolidWhite   = 3,
    MidGray      = 4,
    Magenta      = 5,
    Cyan         = 6
};

enum class StyleFilter : uint32_t {
    Normal          = 0,
    InvertRGB       = 1,
    AlphaMask       = 2,
    InvertAlpha     = 3,
    Grayscale       = 4,
    SilhouetteWhite = 5,
    SilhouetteBlack = 6,
    AutoOutline     = 7
};

struct PreviewSettings {
    ScaleMode      scaleMode        = ScaleMode::Nearest;
    BackgroundMode backgroundMode   = BackgroundMode::DarkChecker;
    StyleFilter    styleFilter      = StyleFilter::Normal;
    int            speedPresetIndex = 3; // 1.0x
    bool           flipH            = false;
    bool           flipV            = false;
    bool           usePixelAspect   = true;
    bool           showPixelGrid    = false;
    bool           showBounds       = true;
    bool           showHiddenLayers = false;
    bool           toolbarExpanded  = false;

    static constexpr wchar_t kRegSubKey[] = L"Software\\AppDataLow\\Software\\AsepritePreviewHandler";

    void Load() noexcept {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return;
        auto readDword = [&](const wchar_t* name, uint32_t def) -> uint32_t {
            DWORD val = def, sz = sizeof(val), type = 0;
            if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<BYTE*>(&val), &sz) == ERROR_SUCCESS && type == REG_DWORD) {
                return val;
            }
            return def;
        };
        uint32_t sm = readDword(L"ScaleMode", 0);      if (sm <= 2) scaleMode = static_cast<ScaleMode>(sm);
        uint32_t bg = readDword(L"BackgroundMode", 0); if (bg <= 6) backgroundMode = static_cast<BackgroundMode>(bg);
        uint32_t sf = readDword(L"StyleFilter", 0);    if (sf <= 7) styleFilter = static_cast<StyleFilter>(sf);
        uint32_t sp = readDword(L"SpeedPreset", 3);    if (sp <= 11) speedPresetIndex = static_cast<int>(sp);
        flipH            = readDword(L"FlipH", 0) != 0;
        flipV            = readDword(L"FlipV", 0) != 0;
        usePixelAspect   = readDword(L"UsePixelAspect", 1) != 0;
        showPixelGrid    = readDword(L"ShowPixelGrid", 0) != 0;
        showBounds       = readDword(L"ShowBounds", 1) != 0;
        showHiddenLayers = readDword(L"ShowHiddenLayers", 0) != 0;
        toolbarExpanded  = readDword(L"ToolbarExpanded", 0) != 0;
        RegCloseKey(hKey);
    }

    void Save() const noexcept {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) return;
        auto writeDword = [&](const wchar_t* name, uint32_t val) {
            DWORD d = val;
            RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&d), sizeof(d));
        };
        writeDword(L"ScaleMode", static_cast<uint32_t>(scaleMode));
        writeDword(L"BackgroundMode", static_cast<uint32_t>(backgroundMode));
        writeDword(L"StyleFilter", static_cast<uint32_t>(styleFilter));
        writeDword(L"SpeedPreset", static_cast<uint32_t>(speedPresetIndex));
        writeDword(L"FlipH", flipH ? 1u : 0u);
        writeDword(L"FlipV", flipV ? 1u : 0u);
        writeDword(L"UsePixelAspect", usePixelAspect ? 1u : 0u);
        writeDword(L"ShowPixelGrid", showPixelGrid ? 1u : 0u);
        writeDword(L"ShowBounds", showBounds ? 1u : 0u);
        writeDword(L"ShowHiddenLayers", showHiddenLayers ? 1u : 0u);
        writeDword(L"ToolbarExpanded", toolbarExpanded ? 1u : 0u);
        RegCloseKey(hKey);
    }
};
