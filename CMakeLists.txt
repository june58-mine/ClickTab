cmake_minimum_required(VERSION 3.20)
project(ClickTab VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ensure static CRT on MSVC so ClickTab.exe has zero external DLL dependencies.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(clicktab_core STATIC
    src/config.cpp
    src/exclusion.cpp
    src/hook.cpp
    src/i18n.cpp
    src/startup.cpp
    src/updater.cpp
)

target_include_directories(clicktab_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(clicktab_core PUBLIC
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_link_libraries(clicktab_core PUBLIC
    user32
    gdi32
    shell32
    comctl32
    comdlg32
    advapi32
    ole32
    shlwapi
    dwmapi
    uxtheme
    winhttp
    bcrypt
)

if(MSVC)
    target_compile_options(clicktab_core PUBLIC /W4 /utf-8 $<$<CONFIG:Release>:/O2>)
elseif(MINGW)
    target_compile_options(clicktab_core PUBLIC -Wall -Wextra -Wpedantic $<$<CONFIG:Release>:-O2>)
endif()

# Main GUI executable
add_executable(ClickTab WIN32
    src/main.cpp
    src/ui.cpp
    resources/clicktab.rc
)

target_link_libraries(ClickTab PRIVATE clicktab_core)

if(MSVC)
    target_compile_options(ClickTab PRIVATE /W4 /utf-8 $<$<CONFIG:Release>:/O2>)
    target_link_options(ClickTab PRIVATE /MANIFEST:NO)
elseif(MINGW)
    target_compile_options(ClickTab PRIVATE -Wall -Wextra -Wpedantic -municode $<$<CONFIG:Release>:-O2>)
    target_link_options(ClickTab PRIVATE
        -municode
        "-specs=${CMAKE_CURRENT_SOURCE_DIR}/resources/mingw-no-manifest.spec"
        -static-libgcc
        -static-libstdc++
        -static
        $<$<CONFIG:Release>:-s>
    )
endif()

# Unit tests
enable_testing()
add_executable(clicktab_tests
    tests/test_main.cpp
)
target_link_libraries(clicktab_tests PRIVATE clicktab_core)
if(MINGW)
    target_link_options(clicktab_tests PRIVATE
        -static-libgcc
        -static-libstdc++
        -static
    )
endif()
add_test(NAME clicktab_unit_tests COMMAND clicktab_tests)
