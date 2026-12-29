cmake_minimum_required(VERSION 3.22)

project(papper LANGUAGES CXX)

find_package(Threads REQUIRED)

include(FetchContent)
FetchContent_Declare(
  fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt.git
  GIT_TAG 12.1.0
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(fmt)

set(PAPPER_MAX_TAGS_PER_EVENT 16 CACHE STRING
  "Maximum number of tags in a log call or tag filter")
set(PAPPER_MAX_PATTERN_FIELDS 32 CACHE STRING
  "Maximum number of fields in a formatter pattern")
set(PAPPER_MAX_PATTERN_LENGTH 1024 CACHE STRING
  "Maximum length of a formatter pattern once expanded into a format string")
option(PAPPER_DISABLE_DIAGNOSTICS
  "Don't report papper's internal warnings and errors" OFF)

# Generates a compile_commands.json including the library, tests, example and
# benchmarks 
option(PAPPER_BUILD_COMPILE_COMMANDS
  "Export a compile database for the whole repo (nothing is built)" OFF)
if(PROJECT_IS_TOP_LEVEL AND PAPPER_BUILD_COMPILE_COMMANDS)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

add_library(papper
  src/papper.cpp
  src/diagnostics.cpp
  src/frontend.cpp
  src/backend.cpp
  src/sink_store.cpp
  src/util.cpp
)
add_library(papper::papper ALIAS papper)

target_compile_features(papper PUBLIC cxx_std_20)
target_compile_options(papper PRIVATE -Wall -Wextra)

target_compile_definitions(papper
  PUBLIC
    PAPPER_MAX_TAGS_PER_EVENT=${PAPPER_MAX_TAGS_PER_EVENT}
    PAPPER_MAX_PATTERN_FIELDS=${PAPPER_MAX_PATTERN_FIELDS}
    PAPPER_MAX_PATTERN_LENGTH=${PAPPER_MAX_PATTERN_LENGTH}
    $<$<BOOL:${PAPPER_DISABLE_DIAGNOSTICS}>:PAPPER_DISABLE_DIAGNOSTICS>
)

target_include_directories(papper PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_link_libraries(papper
  PUBLIC
    Threads::Threads
    fmt::fmt
)

if(PROJECT_IS_TOP_LEVEL AND PAPPER_BUILD_COMPILE_COMMANDS)
  add_subdirectory(tests EXCLUDE_FROM_ALL)
  add_subdirectory(example EXCLUDE_FROM_ALL)
  add_subdirectory(benchmark EXCLUDE_FROM_ALL)

  # Headers have no entries of their own in a compile database, so for a
  # header clangd borrows the command of some source file it guesses is
  # similar. That guess may be a file which doesn't use what the header needs,
  # e.g. a fetched dependency, and then its includes fail. These never-built
  # targets give each header its own entry, with the flags of `uses`
  function(papper_header_entries name uses dir)
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS ${dir}/*.h)
    add_library(${name} OBJECT EXCLUDE_FROM_ALL ${headers})
    set_source_files_properties(${headers} PROPERTIES
      LANGUAGE CXX
      COMPILE_OPTIONS "-xc++-header")
    target_link_libraries(${name} PRIVATE ${uses})
  endfunction()

  papper_header_entries(papper-headers papper::papper
    ${CMAKE_CURRENT_SOURCE_DIR}/include/papper)
  papper_header_entries(papper-test-headers papper-test-main
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/helpers)
endif()
