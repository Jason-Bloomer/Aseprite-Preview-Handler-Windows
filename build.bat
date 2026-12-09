@echo off
setlocal
cmake -B "%~dp0build" -A x64 "%~dp0."
if errorlevel 1 exit /b 1
cmake --build "%~dp0build" --config Release
if errorlevel 1 exit /b 1
echo.
echo Build complete:
echo   DLL:  %~dp0build\Release\AsepritePreviewHandler.dll
echo   Test: %~dp0build\Release\AsepritePreviewTest.exe
endlocal
