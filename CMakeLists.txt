cmake_minimum_required(VERSION 3.16)
project(PageForgeLite VERSION 1.0.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Language and build settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PAGEFORGE_BUILD_TESTS "Build the GoogleTest unit/integration tests" ON)
option(PAGEFORGE_ENABLE_ASAN "Build with AddressSanitizer (and UBSan on GCC/Clang)" OFF)
option(PAGEFORGE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(PAGEFORGE_STATIC_RUNTIME "MinGW only: link libstdc++/libgcc statically so the .exe runs outside MSYS2" ON)

# Common compile options for every target of this project.
add_library(pageforge_options INTERFACE)
if(MSVC)
  target_compile_options(pageforge_options INTERFACE /W4 /permissive- /utf-8)
  if(PAGEFORGE_WARNINGS_AS_ERRORS)
    target_compile_options(pageforge_options INTERFACE /WX)
  endif()
else()
  target_compile_options(pageforge_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
                                                     -Wsign-conversion -Wold-style-cast)
  if(PAGEFORGE_WARNINGS_AS_ERRORS)
    target_compile_options(pageforge_options INTERFACE -Werror)
  endif()
endif()

if(PAGEFORGE_ENABLE_ASAN)
  if(MSVC)
    target_compile_options(pageforge_options INTERFACE /fsanitize=address /Zi)
  else()
    set(PAGEFORGE_SAN_FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined
                            -fno-omit-frame-pointer -g)
    target_compile_options(pageforge_options INTERFACE ${PAGEFORGE_SAN_FLAGS})
    target_link_options(pageforge_options INTERFACE -fsanitize=address,undefined)
  endif()
  message(STATUS "PageForge: AddressSanitizer build enabled")
endif()

if(MINGW AND PAGEFORGE_STATIC_RUNTIME AND NOT PAGEFORGE_ENABLE_ASAN)
  target_link_options(pageforge_options INTERFACE -static)
endif()

# ---------------------------------------------------------------------------
# Core library: buffer pool, policies, readers, indexes
# ---------------------------------------------------------------------------
add_library(pageforge_core STATIC
  src/buffer_pool.cpp
  src/trace_reader.cpp
  src/output.cpp
  src/policy_factory.cpp
  src/lru_policy.cpp
  src/clock_policy.cpp
  src/lru2_policy.cpp
  src/arc_policy.cpp
  src/ops_reader.cpp
  src/extendible_hash.cpp
  src/bplus_tree.cpp
)
target_include_directories(pageforge_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(pageforge_core PUBLIC pageforge_options)

# ---------------------------------------------------------------------------
# Executables (names are part of the grading contract)
# ---------------------------------------------------------------------------
add_executable(sim apps/sim_main.cpp)
target_link_libraries(sim PRIVATE pageforge_core)

add_executable(index_sim apps/index_sim_main.cpp)
target_link_libraries(index_sim PRIVATE pageforge_core)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()
include(${CMAKE_CURRENT_SOURCE_DIR}/tests/cli/cli_tests.cmake)

if(PAGEFORGE_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  add_subdirectory(tests)
endif()
