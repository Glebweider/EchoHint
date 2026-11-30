cmake_minimum_required(VERSION 3.20)
project(EchoHint LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui)
set(IMGUI_SOURCES
        ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
        ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)

file(GLOB_RECURSE ECHOHINT_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
)

add_executable(${PROJECT_NAME} WIN32
        ${ECHOHINT_SOURCES}
        ${IMGUI_SOURCES}
)

target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
)

target_link_libraries(${PROJECT_NAME} PRIVATE
        d3d11
        dxgi
        dwmapi
        d3dcompiler
        gdi32
        ole32
        uuid
        crypt32
        shell32
        winhttp
        windowsapp
        windowscodecs
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8
            "$<$<CONFIG:Release>:/GS;/guard:cf;/GL>")
    target_link_options(${PROJECT_NAME} PRIVATE
            "$<$<CONFIG:Release>:/LTCG;/GUARD:CF;/DYNAMICBASE;/NXCOMPAT;/OPT:REF;/OPT:ICF;/DEBUG:NONE>")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
            $<$<CONFIG:Release>:IMGUI_DISABLE_DEBUG_TOOLS>)
    target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _HAS_STD_BYTE=0)
endif()