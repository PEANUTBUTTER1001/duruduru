cmake_minimum_required(VERSION 3.24)
project(duruduru VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# 추가 설치 없이 실행되도록 C++ 런타임을 실행 파일에 포함
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/utf-8 /W4 /permissive- /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00)

add_library(dd_core STATIC src/core/model.cpp src/core/engine.cpp src/core/json.cpp src/core/book.cpp)
add_library(dd_win STATIC src/win/platform.cpp)
target_link_libraries(dd_win PUBLIC dd_core user32 gdi32 dwmapi shell32 shlwapi shcore ole32 oleaut32 propsys version)

enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE dd_core user32)
add_test(NAME core COMMAND core_tests)
add_executable(win_tests tests/win_tests.cpp)
target_link_libraries(win_tests PRIVATE dd_win)
add_test(NAME win COMMAND win_tests)
