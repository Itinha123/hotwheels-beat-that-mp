cmake_minimum_required(VERSION 3.16)

# Compatibilidade com CMake 4.x para subprojetos antigos (ex.: MinHook)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

project(BeatThatMod LANGUAGES C CXX)

# Trava obrigatoria de arquitetura 32-bit (Win32 / x86)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR
        "BeatThatMod DEVE ser compilado exclusivamente em 32-bit (Win32 / x86)! "
        "Configure com: cmake -B build -G \"Visual Studio 17 2022\" -A Win32"
    )
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Runtime estatico (/MT) para evitar dependencias externas de VCRUNTIME no jogo de 2007
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)

FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        v1.3.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(minhook)

add_library(BeatThatMod SHARED
    src/dllmain.cpp
    src/Config.h
    src/PatternScanner.h
    src/GameMemory.h
    src/Mechanics.h
    src/AIController.h
    src/Diagnostics.h
    src/NameplateOverlay.h
    src/Multiplayer.h
)

set_target_properties(BeatThatMod PROPERTIES
    PREFIX ""
    SUFFIX ".asi"
    OUTPUT_NAME "BeatThatMod"
)

target_include_directories(BeatThatMod PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(BeatThatMod PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(BeatThatMod PRIVATE
        /W4
        /permissive-
        /utf-8
    )
endif()

target_link_libraries(BeatThatMod PRIVATE
    minhook
    user32
    kernel32
    advapi32
    ws2_32
)

# Copia o BeatThatMod.ini padrao ao lado do .asi apos compilar
add_custom_command(TARGET BeatThatMod POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/BeatThatMod.ini"
        "$<TARGET_FILE_DIR:BeatThatMod>/BeatThatMod.ini"
    COMMENT "Copiando BeatThatMod.ini para a pasta de saida..."
)
