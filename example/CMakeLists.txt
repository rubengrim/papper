cmake_minimum_required(VERSION 3.22)

project(papper-example LANGUAGES CXX)

add_compile_options(-O3 -Wall -Wextra -pedantic)

# Only add papper when configured standalone. When the top-level
# CMakeLists.txt adds this folder for its compile database, papper::papper
# already exists
if(NOT TARGET papper::papper)
  add_subdirectory(.. papper)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

add_executable(example main.cpp)
target_link_libraries(example PRIVATE papper::papper)
target_compile_definitions(example PRIVATE PAPPER_DEFINE_SHORT_NAMES PAPPER_DEFINE_VERY_SHORT_NAMES)
