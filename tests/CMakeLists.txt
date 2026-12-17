# ============================================================================
# C++23 Operator Tests (Catch2)
# ============================================================================

# rtacc C++23 operator tests
add_executable(test_rtacc_cpp
    rtacc/test_rtacc_ops.cpp
)
target_link_libraries(test_rtacc_cpp PRIVATE
    rtaxx
    Catch2::Catch2WithMain
)
target_include_directories(test_rtacc_cpp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/rtacc"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/rtacc/operators"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
target_compile_features(test_rtacc_cpp PRIVATE cxx_std_23)

# Tool tests (Unity)
add_executable(test_tools
    tools/test_tpl.cpp
)
target_link_libraries(test_tools PRIVATE
    unity::framework
)
target_include_directories(test_tools PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools"
)
target_compile_features(test_tools PRIVATE c_std_23)
