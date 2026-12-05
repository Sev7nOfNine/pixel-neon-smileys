cmake_minimum_required(VERSION 3.20)
project(PixelNeonSmileys LANGUAGES C CXX)

# Pixel Neon Smileys : une fenetre a smileys pour Windows. Mel & Ada.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)
set(SORTIE ${CMAKE_SOURCE_DIR}/build/PixelNeonSmileys CACHE PATH "Dossier de sortie")

# La fenetre native de Steady Frame : Win32, D3D11 et Dear ImGui.
# Les emojis en couleurs : DirectWrite + Direct2D les dessinent dans une planche que ImGui affiche.
add_executable(PixelNeonSmileys WIN32
    src/app/main.cpp
    src/app/app.rc
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(PixelNeonSmileys PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
# IMGUI_USE_WCHAR32 : sans lui, les champs changeaient les emojis en « � »
target_compile_definitions(PixelNeonSmileys PRIVATE UNICODE _UNICODE IMGUI_USE_WCHAR32)
target_compile_options(PixelNeonSmileys PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
target_link_libraries(PixelNeonSmileys PRIVATE d3d11 dxgi dwmapi shcore d2d1 dwrite windowscodecs propsys)
# Sans administrateur
target_link_options(PixelNeonSmileys PRIVATE "/MANIFESTUAC:level='asInvoker' uiAccess='false'")

set_target_properties(PixelNeonSmileys PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY_RELEASE ${SORTIE}
    RUNTIME_OUTPUT_DIRECTORY_DEBUG ${SORTIE})
