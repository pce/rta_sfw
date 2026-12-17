cmake_minimum_required(VERSION 3.14)
project(RTA_SFW C CXX)

# Set C++23 standard for C++ targets
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_C_STANDARD 23)

# Fetch Catch2 testing framework for C++ tests
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

# Fetch Unity testing framework for C tests
include(FetchContent)
FetchContent_Declare(
    unity
    GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
    GIT_TAG        v2.6.0
)
FetchContent_MakeAvailable(unity)

# ============================================================================
# C Library: rta_sfw (core C API)
# ============================================================================
add_library(rta_sfw STATIC
    src/rta_sfw.c
)
target_include_directories(rta_sfw PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(rta_sfw PUBLIC c_std_23)

# ============================================================================
# C Library: rta_sfw_abi (ABI compatibility layer)
# ============================================================================
add_library(rta_sfw_abi STATIC
    src/rta_sfw_abi.c
)
target_include_directories(rta_sfw_abi PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(rta_sfw_abi PUBLIC c_std_23)

# ============================================================================
# C++ Library: rtaxx (C++23 operators)
# ============================================================================
add_library(rtaxx INTERFACE)
target_include_directories(rtaxx INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/rtacc"
)
target_compile_features(rtaxx INTERFACE cxx_std_23)

# ============================================================================
# Static Library: rta_sample_io (file I/O)
# ============================================================================
add_library(rta_sample_io STATIC
    examples/common/rta_sample_io.c
)
target_include_directories(rta_sample_io PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/common"
)
target_compile_features(rta_sample_io PRIVATE c_std_23)

# ============================================================================
# Executables
# ============================================================================

# CLI example
add_executable(rta_cli
    examples/cli/main.cpp
)
target_link_libraries(rta_cli PRIVATE
    rtaxx
    rta_sample_io
)
target_include_directories(rta_cli PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/cli"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/rtacc"
)
target_compile_features(rta_cli PRIVATE cxx_std_23)

# SDL3 example (requires SDL3, not available)
# add_executable(rta_sdl3_live
#     examples/sdl3/main.cpp
# )
# target_link_libraries(rta_sdl3_live PRIVATE
#     rtaxx
#     rta_sfw_abi
#     rta_sample_io
#     SDL3::SDL3
# )
# target_include_directories(rta_sdl3_live PRIVATE
#     "${CMAKE_CURRENT_SOURCE_DIR}/includes"
#     "${CMAKE_CURRENT_SOURCE_DIR}/examples/sdl3"
#     "${CMAKE_CURRENT_SOURCE_DIR}/includes/rtacc"
# )
# target_compile_features(rta_sdl3_live PRIVATE cxx_std_23)

# Batch runner (headless)
add_executable(rta_ab_batch
    examples/common/ab_batch_runner.c
    examples/common/rta_sample_io.c
    examples/common/rta_sndfile_io.c
)
target_link_libraries(rta_ab_batch PRIVATE
    rta_sfw_abi
    rta_sample_io
    rta_sndfile_io
)
target_include_directories(rta_ab_batch PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/examples/common"
)
target_compile_features(rta_ab_batch PRIVATE c_std_23)

# ============================================================================
# Tests
# ============================================================================

add_subdirectory(tests)

# ============================================================================
# Test Targets
# ============================================================================

add_custom_target(RTA_BUILD_TESTS
    DEPENDS test_rta_sfw test_rta_sfw_abi test_rtaxx_cpp test_rtacc_cpp test_tools
)

add_custom_target(RTA_RUN_TESTS
    DEPENDS RTA_BUILD_TESTS
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
)

# ============================================================================
# Add Tests to CTest
# ============================================================================

add_test(NAME TestRTASFW_C COMMAND test_rta_sfw)
add_test(NAME TestRTASFW_ABI COMMAND test_rta_sfw_abi)
add_test(NAME TestRTAXX_CPP COMMAND test_rtaxx_cpp)
add_test(NAME TestRTACC_CPP COMMAND test_rtacc_cpp)
add_test(NAME TestTOOLS COMMAND test_tools)

# ============================================================================
# Installation
# ============================================================================

install(TARGETS rta_sfw rta_sfw_abi rtaxx
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

install(DIRECTORY includes/
    DESTINATION include/RTA_SFW
)

install(DIRECTORY includes/rtacc/
    DESTINATION include/RTA_SFW/rtacc
)

install(DIRECTORY includes/rtacc/operators/
    DESTINATION include/RTA_SFW/rtacc/operators
)

install(FILES
    includes/rtacc/RtaSfwOps.hpp
    includes/rtacc/RtaOperatorCore.hpp
    includes/rtacc/OperatorPipeline.hpp
    DESTINATION include/RTA_SFW/rtacc
)
