include(FetchContent)

find_package(GTest QUIET)
if(NOT GTest_FOUND)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

add_library(orchard_test_support INTERFACE)
target_include_directories(orchard_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_compile_definitions(orchard_test_support INTERFACE
  ORCHARD_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

function(orchard_add_tests name)
  cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
  add_executable(${name} ${ARG_SOURCES})
  target_link_libraries(${name} PRIVATE
    orchard::dot orchard_test_support GTest::gtest_main)
  target_compile_features(${name} PRIVATE cxx_std_23)
  if(MSVC)
    target_compile_options(${name} PRIVATE /W4 /permissive-)
  else()
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  gtest_discover_tests(${name} DISCOVERY_MODE PRE_TEST)
endfunction()

add_subdirectory(base)
add_subdirectory(model)
add_subdirectory(schema)
add_subdirectory(syntax)
add_subdirectory(integration)

if(TARGET orchard_codegen)
  add_subdirectory(codegen)
endif()
