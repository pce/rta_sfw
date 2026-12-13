cmake_minimum_required(VERSION 3.24)
project(rta_sfw_cpp23 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

option(RTA_BUILD_RAYLIB "Build Raylib example" ON)
option(RTA_BUILD_SDL3   "Build SDL3 example" ON)

include(FetchContent)
set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/deps" CACHE PATH "Fetched dependencies directory" FORCE)

# ============================================================================
# Pure C++23 Zero-Copy Operators Library (SDL3-agnostic, no C ABI)
# ============================================================================

add_library(rta_ops INTERFACE)
target_compile_features(rta_ops INTERFACE cxx_std_23)
target_include_directories(rta_ops
    INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/includes"
        "${CMAKE_CURRENT_SOURCE_DIR}/includes/operators"
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(rta_ops INTERFACE -Wall -Wextra -Wpedantic)
endif()

# ============================================================================
# Raylib Example (Pure C++23)
# ============================================================================

if(RTA_BUILD_RAYLIB)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG        5.5
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(raylib)

    add_executable(rta_raylib_simple examples/raylib/simple.cpp)
    target_link_libraries(rta_raylib_simple PRIVATE rta_ops raylib)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(rta_raylib_simple PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

# ============================================================================
# SDL3 Examples (Pure C++23)
# ============================================================================

if(RTA_BUILD_SDL3)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-3.2.8
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(SDL3)

    add_executable(rta_sdl3_finalizer_cpp examples/sdl3/FinalizerCli.cpp)
    target_link_libraries(rta_sdl3_finalizer_cpp PRIVATE rta_ops SDL3::SDL3)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(rta_sdl3_finalizer_cpp PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()