# GoogleTest unit and integration tests.
#
# GoogleTest is located in this order:
#   1. an installed package (find_package(GTest), e.g. Ubuntu libgtest-dev,
#      MSYS2 mingw-w64-x86_64-gtest, vcpkg)
#   2. a local source tree given with -DPAGEFORGE_GTEST_SOURCE_DIR=<path>
#   3. download of the pinned release with FetchContent (needs network once)
find_package(GTest CONFIG QUIET)
if(NOT TARGET GTest::gtest_main)
  find_package(GTest QUIET)
endif()

if(NOT TARGET GTest::gtest_main)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  set(PAGEFORGE_GTEST_SOURCE_DIR "" CACHE PATH "Local googletest source tree (optional)")
  if(PAGEFORGE_GTEST_SOURCE_DIR)
    add_subdirectory(${PAGEFORGE_GTEST_SOURCE_DIR} ${CMAKE_BINARY_DIR}/_deps/googletest-build EXCLUDE_FROM_ALL)
  else()
    include(FetchContent)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
      URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(googletest)
  endif()
  if(NOT TARGET GTest::gtest_main)
    add_library(GTest::gtest_main ALIAS gtest_main)
  endif()
endif()

add_executable(pageforge_tests
  test_buffer_pool.cpp
  test_policies.cpp
  test_arc.cpp
  test_hash.cpp
  test_bplus_tree.cpp
  test_readers.cpp
  test_integration.cpp
)
target_link_libraries(pageforge_tests PRIVATE pageforge_core GTest::gtest_main)
target_compile_definitions(pageforge_tests PRIVATE PAGEFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

include(GoogleTest)
gtest_discover_tests(pageforge_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS unit)
