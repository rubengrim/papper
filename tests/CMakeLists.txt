cmake_minimum_required(VERSION 3.22)

project(papper-tests LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

include(FetchContent)
FetchContent_Declare(
  doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG v2.4.12
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(doctest)

# Optional sanitizer, e.g. -DPAPPER_SANITIZE=thread or -DPAPPER_SANITIZE=address
set(PAPPER_SANITIZE "" CACHE STRING "Sanitizer to build the tests with")
if(PAPPER_SANITIZE)
  add_compile_options(-fsanitize=${PAPPER_SANITIZE} -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${PAPPER_SANITIZE})
endif()

# Only add papper when configured standalone. When the top-level
# CMakeLists.txt adds this folder for its compile database, papper::papper
# already exists
#
# Must come after the sanitizer flags, so the compiled library gets them too
if(NOT TARGET papper::papper)
  add_subdirectory(.. papper)
endif()

# Shared doctest main + test helpers
add_library(papper-test-main STATIC test_main.cpp)
target_link_libraries(papper-test-main PUBLIC papper::papper doctest::doctest)
target_include_directories(papper-test-main PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(papper-test-main PUBLIC -Wall -Wextra)

enable_testing()

# ---------------------------------------------------------------------------
# Unit tests
#
# Test the internal building blocks directly. None of these start the backend
# thread, so they can all live in one executable.
# ---------------------------------------------------------------------------
add_executable(papper-unit-tests
  unit/test_queue.cpp
  unit/test_codec.cpp
  unit/test_tags.cpp
  unit/test_filter.cpp
  unit/test_pattern.cpp
  unit/test_json_formatter.cpp
  unit/test_color.cpp
  unit/test_time.cpp
  unit/test_time_format.cpp
  unit/test_diagnostics.cpp
  unit/test_frontend.cpp
)
target_link_libraries(papper-unit-tests PRIVATE papper-test-main)
add_test(NAME unit COMMAND papper-unit-tests)

# ---------------------------------------------------------------------------
# Integration tests
#
# Test through the public API with the real backend running. The backend and
# the sink store are process-wide singletons, so each area gets its own
# executable / process.
# ---------------------------------------------------------------------------
function(papper_integration_test name)
  add_executable(papper-test-${name} integration/test_${name}.cpp)
  target_link_libraries(papper-test-${name} PRIVATE papper-test-main)
  add_test(NAME integration-${name} COMMAND papper-test-${name})
endfunction()

papper_integration_test(logging)
papper_integration_test(sinks)
papper_integration_test(config)
papper_integration_test(exclusivity)
papper_integration_test(global_config)
papper_integration_test(backend)
papper_integration_test(threads)
papper_integration_test(compile_time_level)
# Second translation unit with every level compiled out
target_sources(papper-test-compile_time_level PRIVATE
  integration/test_compile_time_level_off.cpp)
papper_integration_test(many_sinks)
papper_integration_test(remove_default_sink)
papper_integration_test(shutdown)

# Helper program that the shutdown tests run as a subprocess, since they need
# to observe what happens when a process using papper exits
add_executable(papper-shutdown-helper integration/shutdown_helper.cpp)
target_link_libraries(papper-shutdown-helper PRIVATE papper::papper)
target_compile_options(papper-shutdown-helper PRIVATE -Wall -Wextra)
add_dependencies(papper-test-shutdown papper-shutdown-helper)
target_compile_definitions(papper-test-shutdown PRIVATE
  PAPPER_SHUTDOWN_HELPER_PATH="$<TARGET_FILE:papper-shutdown-helper>")

get_property(papper_all_tests DIRECTORY PROPERTY TESTS)
set_tests_properties(${papper_all_tests} PROPERTIES TIMEOUT 180)
