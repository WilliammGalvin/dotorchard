# `dotorchard` CLI, built on petal.
#
# Petal is POSIX-only, so this target is skipped on Windows (the library and
# tests still build there). Petal comes from PETAL_SOURCE_DIR, an installed
# petal package, or FetchContent (pinned below) as a last resort.
set(PETAL_SOURCE_DIR "" CACHE PATH
  "Path to the petal source tree (enables the petal-powered dotorchard CLI)")
option(ORCHARD_DOT_FETCH_PETAL
  "Fetch petal with FetchContent when no PETAL_SOURCE_DIR or installed petal is found"
  ON)

if(WIN32)
  message(STATUS "dotorchard CLI skipped: petal is POSIX-only")
  return()
endif()

set(_dotorchard_have_petal FALSE)
if(PETAL_SOURCE_DIR)
  if(NOT EXISTS "${PETAL_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
      "PETAL_SOURCE_DIR does not point at a petal checkout: "
      "${PETAL_SOURCE_DIR}")
  endif()
  # Build petal's library and codegen tools in-tree; they link against this
  # project's orchard::dot, so no version pinning is involved.
  set(PETAL_BUILD_CODEGEN ON)
  get_filename_component(_petal_abs "${PETAL_SOURCE_DIR}" ABSOLUTE)
  add_subdirectory("${_petal_abs}" "${CMAKE_CURRENT_BINARY_DIR}/_petal")
  set(_dotorchard_have_petal TRUE)
else()
  find_package(petal CONFIG QUIET)
  if(petal_FOUND)
    set(_dotorchard_have_petal TRUE)
  elseif(ORCHARD_DOT_FETCH_PETAL)
    include(FetchContent)
    set(PETAL_BUILD_CODEGEN ON CACHE BOOL "" FORCE)
    FetchContent_Declare(petal
      GIT_REPOSITORY https://github.com/williammgalvin/petal.git
      GIT_TAG v1.1.0)
    FetchContent_MakeAvailable(petal)
    set(_dotorchard_have_petal TRUE)
  endif()
endif()

if(NOT _dotorchard_have_petal)
  message(STATUS
    "dotorchard CLI skipped: set PETAL_SOURCE_DIR, install petal, or enable ORCHARD_DOT_FETCH_PETAL")
  return()
endif()

add_executable(dotorchard main.cpp)
target_link_libraries(dotorchard PRIVATE orchard::dot orchard_codegen orchard_lsp petal::petal)
target_compile_features(dotorchard PRIVATE cxx_std_23)
set_target_properties(dotorchard PROPERTIES
  CXX_EXTENSIONS OFF
  OUTPUT_NAME dotorchard)

if(MSVC)
  target_compile_options(dotorchard PRIVATE /W4 /permissive-)
else()
  target_compile_options(dotorchard PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(NOT COMMAND petal_add_cli)
  set(_dotorchard_petal_cmake "")
  if(DEFINED PETAL_CMAKE_DIR AND EXISTS "${PETAL_CMAKE_DIR}/PetalCodegen.cmake")
    set(_dotorchard_petal_cmake "${PETAL_CMAKE_DIR}/PetalCodegen.cmake")
  elseif(PETAL_SOURCE_DIR AND EXISTS "${PETAL_SOURCE_DIR}/cmake/PetalCodegen.cmake")
    set(_dotorchard_petal_cmake "${PETAL_SOURCE_DIR}/cmake/PetalCodegen.cmake")
  elseif(DEFINED petal_SOURCE_DIR AND EXISTS "${petal_SOURCE_DIR}/cmake/PetalCodegen.cmake")
    set(_dotorchard_petal_cmake "${petal_SOURCE_DIR}/cmake/PetalCodegen.cmake")
  endif()
  if(_dotorchard_petal_cmake STREQUAL "")
    message(FATAL_ERROR
      "dotorchard CLI: PetalCodegen.cmake not found for the petal package in use")
  endif()
  include("${_dotorchard_petal_cmake}")
endif()
petal_add_cli(dotorchard SPEC dotorchard.cli.orchard)

if(ORCHARD_DOT_INSTALL)
  install(TARGETS dotorchard
    EXPORT orchard-dot-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
