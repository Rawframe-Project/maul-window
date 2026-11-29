# Maul Window against its rivals, on the same work: built and run on
# demand by tools/compare/run.sh, never by CI (timings are no gate). Each
# rival is fetched at a fixed commit, so a run measures the same code
# until this file changes. Linux only: the harnesses drive X11 and
# Wayland, and the injector the X server's XTEST and /dev/uinput.

cmake_minimum_required(VERSION 3.25)
project(maul_window_compare LANGUAGES C)

set(CMAKE_C_STANDARD 23)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
find_package(PkgConfig REQUIRED)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb xcb-xtest)

# Maul Window from this checkout, Release, as it ships, without its tests.
set(MAUL_WINDOW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MAUL_WINDOW_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(MAUL_WINDOW_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(MAUL_WINDOW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. maul-window)

# The rivals, static, with their own CMake files and flags, and with
# only what the comparison reaches: windows, events and joysticks.
FetchContent_Declare(sdl3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG f00dc919ca35b9756316e86c4777392de442f9b2 # release-3.4.20
    GIT_SHALLOW FALSE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
# X extensions SDL uses for no part of the comparison (keeping the screen
# awake, warping a pointer through XTEST), whose development headers the
# workspace does not carry.
set(SDL_X11_XSCRNSAVER OFF CACHE BOOL "" FORCE)
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG d9d6f0f1f967807ffade6598ea9a631ebaf37a56 # 3.5.1
    GIT_SHALLOW FALSE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(sdl3 glfw)

# The shared driver and the injector.
add_library(compare_bench STATIC bench.c devices.c inject.c)
target_include_directories(compare_bench PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(compare_bench PUBLIC PkgConfig::XCB)

# Maul Window's harness reads its gamepad database through the library's
# own header, as the library does.
add_executable(compare_maul compare_maul.c)
target_include_directories(compare_maul PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(compare_maul PRIVATE compare_bench maul-window)

add_executable(compare_sdl3 compare_sdl3.c)
target_link_libraries(compare_sdl3 PRIVATE compare_bench SDL3::SDL3-static)

add_executable(compare_glfw compare_glfw.c)
target_link_libraries(compare_glfw PRIVATE compare_bench glfw)
