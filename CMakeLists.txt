cmake_minimum_required(VERSION 3.20)
project(EchoHint LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Статическая линковка MSVC Runtime в Release, чтобы EchoHint.exe запускался на любой Windows без установки VC++ Redist.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:DebugDLL>")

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
    dcomp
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
    mmdevapi
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/whisper.cpp/CMakeLists.txt")
    set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

    # Автоопределение GPU SDK на машине сборки:
    # Если найден Vulkan SDK или CUDA Toolkit — собираем динамические бэкенды (GGML_BACKEND_DL),
    # чтобы EchoHint.exe у конечного пользователя сам выбирал CUDA -> Vulkan -> CPU без ручной настройки.
    find_package(Vulkan QUIET)
    find_package(CUDAToolkit QUIET)

    set(_ECHOHINT_HAS_VULKAN OFF)
    if(Vulkan_FOUND AND Vulkan_GLSLC_EXECUTABLE)
        set(_ECHOHINT_HAS_VULKAN ON)
    endif()

    set(_ECHOHINT_HAS_CUDA OFF)
    if(CUDAToolkit_FOUND)
        set(_ECHOHINT_HAS_CUDA ON)
    endif()

    if(_ECHOHINT_HAS_VULKAN OR _ECHOHINT_HAS_CUDA)
        set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
        set(GGML_BACKEND_DL ON CACHE BOOL "" FORCE)
        set(GGML_VULKAN ${_ECHOHINT_HAS_VULKAN} CACHE BOOL "" FORCE)
        set(GGML_CUDA ${_ECHOHINT_HAS_CUDA} CACHE BOOL "" FORCE)
        # Кладём EchoHint.exe и все ggml-*.dll / whisper.dll в одну папку (bin/), чтобы ggml_backend_load_all() находил их автоматически.
        set_target_properties(${PROJECT_NAME} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        )
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
        set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    else()
        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(GGML_BACKEND_DL OFF CACHE BOOL "" FORCE)
        set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
        set(GGML_CUDA OFF CACHE BOOL "" FORCE)
    endif()

    if(MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
        set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
        set(GGML_AVX2 ON CACHE BOOL "" FORCE)
        set(GGML_AVX512 OFF CACHE BOOL "" FORCE)
        set(GGML_AVX_VNNI OFF CACHE BOOL "" FORCE)
    endif()

    function(add_whisper_backend)
        if(MSVC)
            foreach(lang C CXX)
                string(REGEX REPLACE "/RTC[1su]+" "" CMAKE_${lang}_FLAGS_DEBUG "${CMAKE_${lang}_FLAGS_DEBUG}")
            endforeach()
            set(CMAKE_MSVC_RUNTIME_CHECKS "")
        endif()
        add_subdirectory(external/whisper.cpp EXCLUDE_FROM_ALL)
    endfunction()
    add_whisper_backend()

    target_link_libraries(${PROJECT_NAME} PRIVATE whisper)
    if(MSVC)
        foreach(_wtgt whisper ggml ggml-base ggml-cpu)
            if(TARGET ${_wtgt})
                target_compile_options(${_wtgt} PRIVATE $<$<CONFIG:Debug>:/O2>)
            endif()
        endforeach()
    endif()
    target_compile_definitions(${PROJECT_NAME} PRIVATE ECHOHINT_HAS_WHISPER=1)
endif()

if(_ECHOHINT_HAS_CUDA AND CUDAToolkit_BIN_DIR)
    file(GLOB _ECHOHINT_CUDA_DLLS
        "${CUDAToolkit_BIN_DIR}/cudart64_*.dll"
        "${CUDAToolkit_BIN_DIR}/cublas64_*.dll"
        "${CUDAToolkit_BIN_DIR}/cublasLt64_*.dll"
        "${CUDAToolkit_BIN_DIR}/x64/cudart64_*.dll"
        "${CUDAToolkit_BIN_DIR}/x64/cublas64_*.dll"
        "${CUDAToolkit_BIN_DIR}/x64/cublasLt64_*.dll"
    )
    if(_ECHOHINT_CUDA_DLLS)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_ECHOHINT_CUDA_DLLS}
                "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
            COMMENT "Copying CUDA runtime DLLs alongside EchoHint.exe"
        )
    endif()
endif()

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8
        "$<$<CONFIG:Release>:/GS;/guard:cf;/GL>")
    target_link_options(${PROJECT_NAME} PRIVATE
        "$<$<CONFIG:Release>:/LTCG;/GUARD:CF;/DYNAMICBASE;/NXCOMPAT;/OPT:REF;/OPT:ICF;/DEBUG:NONE>")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        $<$<CONFIG:Release>:IMGUI_DISABLE_DEBUG_TOOLS>)
    target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _HAS_STD_BYTE=0 ECHOHINT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endif()
