# Petal-powered `orchard` CLI. The interface is declared in
# orchard.cli.orchard and generated at build time with petal's `petal gen`.
#
# Requires petal: either point PETAL_SOURCE_DIR at a petal checkout, or have
# an installed petal package visible. Without petal the `orchard` target is
# skipped (validation coverage falls back to the example CLI), keeping
# default builds dependency-free and portable — petal itself is POSIX-only.
set(PETAL_SOURCE_DIR "" CACHE PATH
    "Path to the petal source tree (enables the petal-powered orchard CLI)")

if(WIN32)
  message(STATUS "orchard CLI skipped: petal is POSIX-only")
  return()
endif()

set(_orchard_have_petal FALSE)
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
  set(_orchard_have_petal TRUE)
else()
  find_package(petal CONFIG QUIET)
  if(petal_FOUND)
    set(_orchard_have_petal TRUE)
  endif()
endif()

if(NOT _orchard_have_petal)
  message(STATUS
    "orchard CLI skipped: set PETAL_SOURCE_DIR or install petal to enable it")
  return()
endif()

add_executable(orchard main.cpp)
target_link_libraries(orchard PRIVATE orchard::dot orchard_codegen petal::petal)
target_compile_features(orchard PRIVATE cxx_std_23)
set_target_properties(orchard PROPERTIES
  CXX_EXTENSIONS OFF
  OUTPUT_NAME orchard)

if(MSVC)
  target_compile_options(orchard PRIVATE /W4 /permissive-)
else()
  target_compile_options(orchard PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()

include("${PETAL_CMAKE_DIR}/PetalCodegen.cmake"
        OPTIONAL RESULT_VARIABLE _orchard_petal_codegen)
if(NOT _orchard_petal_codegen)
  include("${PETAL_SOURCE_DIR}/cmake/PetalCodegen.cmake")
endif()
petal_add_cli(orchard SPEC orchard.cli.orchard)

if(ORCHARD_DOT_INSTALL)
  install(TARGETS orchard
    EXPORT orchard-dot-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
