cmake_minimum_required(VERSION 3.20)
project(GodAmmoVI VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Link MSVC CRT statically (/MT) so the DLL runs on any Windows 10/11 PC
# with no external Visual C++ Redistributable required.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Shared pure state & config library (also used by standalone unit tests)
add_library(godammo_core STATIC
    src/config.cpp
    src/cheat_state.cpp
)
target_include_directories(godammo_core PUBLIC src)
if(MSVC)
    target_compile_options(godammo_core PRIVATE /W4 /O2 /permissive- /utf-8 /EHsc)
endif()

# Dear ImGui v1.91.9b (DX11 + Win32 backends)
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
add_library(imgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
if(MSVC)
    target_compile_options(imgui PRIVATE /O2 /utf-8 /EHsc)
endif()

# Main injectable mod DLL (drop directly into VODKA\mods\)
add_library(GodAmmoVI SHARED
    src/dllmain.cpp
    src/memory.cpp
    src/game_hooks.cpp
    src/overlay.cpp
)
target_include_directories(GodAmmoVI PRIVATE src)
target_compile_definitions(GodAmmoVI PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
)
target_link_libraries(GodAmmoVI PRIVATE
    godammo_core
    imgui
    d3d11
    dxgi
    dwmapi
    user32
    gdi32
    shell32
)
if(MSVC)
    target_compile_options(GodAmmoVI PRIVATE /W4 /O2 /permissive- /utf-8 /EHa)
endif()
set_target_properties(GodAmmoVI PROPERTIES
    OUTPUT_NAME "GodAmmoVI"
    PREFIX ""
    SUFFIX ".dll"
)

# Standalone unit tests
enable_testing()
add_executable(cheat_state_tests
    tests/cheat_state_tests.cpp
)
target_link_libraries(cheat_state_tests PRIVATE godammo_core)
if(MSVC)
    target_compile_options(cheat_state_tests PRIVATE /W4 /O2 /permissive- /utf-8 /EHsc)
endif()
add_test(NAME cheat_state_tests COMMAND cheat_state_tests)
