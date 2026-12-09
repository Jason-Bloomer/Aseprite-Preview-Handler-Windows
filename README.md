# Animated Aseprite Preview Handler for Windows

A lightweight, zero-dependency C++17 / Win32 Windows Explorer Preview Handler (`IPreviewHandler` + `IInitializeWithStream`) for `.ase` and `.aseprite` files.

## Features
- **Zero-bloat, single-instance memory model:** Enforces at most one active preview document, RGBA frame buffer, and GDI backbuffer in `prevhost.exe` at any time. Cel payloads remain zlib-compressed in RAM and only the currently visible frame is composited on demand.
- **No file locking:** Reads via `IInitializeWithStream`, immediately parses and discards the temporary buffer, so you can keep editing and saving in Aseprite while previewing in Explorer.
- **Full Aseprite format support:** 32bpp RGBA, 16bpp Grayscale, 8bpp Indexed, Old/New Palettes, Group visibility inheritance, `zIndex`, Linked Cels, Tags (`Forward`, `Reverse`, `PingPong`, `PingPongReverse`), 15+ Blend Modes, and Aseprite 1.3 Compressed Tilemaps.
- **In-pane controls:**
  - **Row 1:** Play/Pause (`Space`), Prev/Next (`<`/`>`), Tag selector, Speed/FPS override (`0.1x`-`4x`, `6`-`60 FPS`), and `View+` toggle.
  - **Row 2 (Collapsible):** Scaling (`Nearest`, `Integer`, `Bilinear`), Background (`Dark Check`, `Light Check`, `Black`, `White`, `Mid Gray`, `Magenta`, `Cyan`), Style Filters (`Normal`, `Invert RGB`, `Alpha Mask`, `Invert Alpha`, `Grayscale`, `Silhouette White/Black`, `Auto Outline`), `Flip H`, `Flip V`, `PAR`, `Grid`, `VisLyr/AllLyr`, and `Fit`.
- **Shortcuts:** `Space` (Play/Pause), `Left`/`Right` (Step frame), `R` (Reset/Fit), `G` (Grid), `H`/`V` (Flip), `I` (Invert RGB), `B` (Cycle background), Mouse Wheel (Zoom), Drag (Pan), Double-Click (Fit).

## Build & Install (Windows x64)
1. Install Visual Studio (Desktop development with C++) and CMake.
2. Run `build.bat` to compile both `AsepritePreviewHandler.dll` and `AsepritePreviewTest.exe`.
3. Right-click `register.bat` and **Run as Administrator** to register the Explorer Preview Handler for `.ase` and `.aseprite`.
4. To uninstall, right-click `unregister.bat` and **Run as Administrator**.

## Quick Testing Without Registering
Run `build\Release\AsepritePreviewTest.exe` and drag-and-drop any `.ase` or `.aseprite` file onto the window.
