message(STATUS "[Rover] Configuring tests...")

# ---------------------------------------------------------------------------
# rover_tests -- doctest-based unit/integration test runner.
#
# Each subsystem is expected to drop *_test.cpp files into this directory
# (or any subdirectory). A dedicated main() lives in tests/main.cpp.
# ---------------------------------------------------------------------------
rover_glob_sources(_test_sources "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(rover_tests ${_test_sources})

target_link_libraries(rover_tests
    PRIVATE
        Rover::CompileFlags
        Rover::Core
        Rover::Services
        Rover::Modules
        Rover::Platform
        Rover::Doctest
)

# Pure Vulkan access-scope tests use only headers, never initialize a GPU.
if (ROVER_VULKAN)
    target_link_libraries(rover_tests PRIVATE Rover::Vulkan)
    target_compile_definitions(rover_tests PRIVATE ROVER_TEST_VULKAN_SYNC=1)
endif ()

target_include_directories(rover_tests
    PRIVATE
        "${ROVER_ROOT_DIR}"
        "${ROVER_GENERATED_DIR}"
)

set_target_properties(rover_tests PROPERTIES
    FOLDER "Rover"
    OUTPUT_NAME "rover_tests"
)

add_test(NAME rover_tests COMMAND rover_tests)

if (ROVER_EDITOR)
    target_link_libraries(rover_tests PRIVATE Rover::EditorViewport)
    target_link_libraries(rover_tests PRIVATE rover_editor_gui)
    target_compile_definitions(rover_tests PRIVATE ROVER_TEST_EDITOR_VIEWPORT=1)
endif ()
if (ROVER_PLATFORM STREQUAL "linux")
    target_link_libraries(rover_tests PRIVATE SDL3::SDL3)
endif ()

find_program(ROVER_TEST_PYTHON NAMES python3 python REQUIRED)
add_test(NAME rover_script_tests
    COMMAND "${ROVER_TEST_PYTHON}" -m unittest discover
            -s "${ROVER_ROOT_DIR}/misc/scripts/tests" -v)
