cmake_minimum_required(VERSION 3.20)
project(AsepritePreviewHandler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(AsepritePreviewHandler SHARED
    src/DllMain.cpp
    src/PreviewHandler.cpp
    src/PreviewWindow.cpp
    src/AsepritePreviewHandler.def
)

target_compile_definitions(AsepritePreviewHandler PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(AsepritePreviewHandler PRIVATE
    user32
    gdi32
    ole32
    uuid
    shell32
    shlwapi
    advapi32
)

# Optional standalone drag-and-drop test harness (no Explorer restart needed during dev)
add_executable(AsepritePreviewTest WIN32
    src/StandaloneTest.cpp
    src/PreviewWindow.cpp
)

target_compile_definitions(AsepritePreviewTest PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(AsepritePreviewTest PRIVATE
    user32
    gdi32
    shell32
    advapi32
)
