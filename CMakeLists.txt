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

set(APP_SRC src/app/main.cpp src/app/app.cpp src/app/editor.cpp src/app/help.cpp src/app/quick.cpp src/app/parts.cpp src/app/surface.cpp src/app/gfx.cpp src/app/app.rc src/app/app.manifest)
set_source_files_properties(src/app/app.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/app/version.h;${CMAKE_SOURCE_DIR}/src/app/duruduru.ico;${CMAKE_SOURCE_DIR}/src/app/licenses/msvc-stl.txt;${CMAKE_SOURCE_DIR}/src/app/licenses/inno-setup.txt")
set(APP_LIBS dd_win d2d1 dwrite windowscodecs comctl32 imm32 advapi32)
add_executable(duruduru WIN32 ${APP_SRC})
target_link_libraries(duruduru PRIVATE ${APP_LIBS})

enable_testing()
# 화면 자동 검증용. 데이터 폴더와 대상 창을 지정해 사용자의 창과 설정을 건드리지 않음
add_executable(duruduru_uitest WIN32 EXCLUDE_FROM_ALL ${APP_SRC})
target_compile_definitions(duruduru_uitest PRIVATE DD_TEST_HOOKS)
target_link_libraries(duruduru_uitest PRIVATE ${APP_LIBS})

add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE dd_core user32)
add_test(NAME core COMMAND core_tests)
add_executable(win_tests tests/win_tests.cpp)
target_link_libraries(win_tests PRIVATE dd_win)
add_test(NAME win COMMAND win_tests)
