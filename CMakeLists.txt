cmake_minimum_required(VERSION 3.21)
project(GoddessOverlay LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui-1.91.8")
set(MINHOOK_DIR "${CMAKE_SOURCE_DIR}/third_party/minhook-1.3.3")

add_library(imgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx12.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_compile_options(imgui PRIVATE /utf-8)

add_library(GoddessOverlay SHARED
    src/dllmain.cpp
    src/hooks.cpp
    src/renderer.cpp
    src/overlay.cpp
    src/ipc.cpp
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
target_include_directories(GoddessOverlay PRIVATE
    src
    "${MINHOOK_DIR}/include"
    "${MINHOOK_DIR}/src"
    "${MINHOOK_DIR}/src/hde"
)
target_compile_options(GoddessOverlay PRIVATE /utf-8)
target_link_libraries(GoddessOverlay PRIVATE imgui d3d11 d3d12 dxgi dxguid)
set_target_properties(GoddessOverlay PROPERTIES
    OUTPUT_NAME "GoddessOverlay"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_executable(GoddessInjector src/injector.cpp src/injector.rc)
target_compile_options(GoddessInjector PRIVATE /utf-8)
target_link_libraries(GoddessInjector PRIVATE psapi)
target_link_options(GoddessInjector PRIVATE "/MANIFEST:NO")
set_target_properties(GoddessInjector PROPERTIES
    OUTPUT_NAME "GoddessInjector"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
