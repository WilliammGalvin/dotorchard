# OrchardDotCodegen.cmake
#
# Build-time C++ header generation from .orchard schema files.
#
# orchard_dot_generate_header(<out-var>
#   SCHEMA <path>      Schema file (.orchard). Relative paths resolve
#                      against CMAKE_CURRENT_SOURCE_DIR.
#   [NAME <root>]      Root struct name (default: schema file stem with a
#                      trailing ".schema" removed, matching `dotorchard gen`).
#   [NAMESPACE <ns>]   Generated namespace (default: none).
#   [OUTPUT <path>]    Output header (default:
#                      ${CMAKE_CURRENT_BINARY_DIR}/<NAME>.hpp).
#   [TARGET <name>]    Name of the custom target guarding generation
#                      (default: orchard_dot_generate_<NAME>; must be unique).
# )
#
# Requires the `dotorchard` executable target: dotorchard in a
# FetchContent/add_subdirectory build with ORCHARD_DOT_BUILD_TOOLS=ON, or
# orchard::dotorchard from an installed orchard-dot package.
# Sets <out-var> to the header path in the calling scope.
#
# Just build: list the header among your target's sources (or order the
# target on <TARGET>) and add the binary dir to its include path:
#
#   orchard_dot_generate_header(APP_HEADER SCHEMA app.schema.orchard
#     NAMESPACE app_model)
#   add_executable(app main.cpp ${APP_HEADER})
#   target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
#   target_link_libraries(app PRIVATE orchard::dot)
function(orchard_dot_generate_header out_var)
  cmake_parse_arguments(ARG "" "SCHEMA;NAME;NAMESPACE;OUTPUT;TARGET" "" ${ARGN})

  if(NOT ARG_SCHEMA)
    message(FATAL_ERROR "orchard_dot_generate_header: SCHEMA is required")
  endif()

  if(TARGET dotorchard)
    set(gen_target dotorchard)
  elseif(TARGET orchard::dotorchard)
    set(gen_target orchard::dotorchard)
  else()
    message(FATAL_ERROR "orchard_dot_generate_header: no dotorchard executable target found (set ORCHARD_DOT_BUILD_TOOLS=ON)")
  endif()

  if(IS_ABSOLUTE "${ARG_SCHEMA}")
    set(schema "${ARG_SCHEMA}")
  else()
    set(schema "${CMAKE_CURRENT_SOURCE_DIR}/${ARG_SCHEMA}")
  endif()

  if(NOT ARG_NAME)
    get_filename_component(stem "${schema}" NAME_WE)
    string(REGEX REPLACE "\\.schema$" "" ARG_NAME "${stem}")
  endif()

  if(NOT ARG_OUTPUT)
    set(ARG_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${ARG_NAME}.hpp")
  elseif(NOT IS_ABSOLUTE "${ARG_OUTPUT}")
    set(ARG_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${ARG_OUTPUT}")
  endif()
  get_filename_component(output_dir "${ARG_OUTPUT}" DIRECTORY)

  if(NOT ARG_TARGET)
    set(ARG_TARGET "orchard_dot_generate_${ARG_NAME}")
  endif()

  set(namespace_args "")
  if(ARG_NAMESPACE)
    set(namespace_args --namespace "${ARG_NAMESPACE}")
  endif()

  add_custom_command(
    OUTPUT "${ARG_OUTPUT}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
    COMMAND "${gen_target}" gen "${schema}"
            --name "${ARG_NAME}"
            ${namespace_args}
            --output "${ARG_OUTPUT}"
    DEPENDS "${gen_target}" "${schema}"
    VERBATIM
    COMMENT "Generating ${ARG_OUTPUT} from ${schema}")

  add_custom_target("${ARG_TARGET}" DEPENDS "${ARG_OUTPUT}")

  set(${out_var} "${ARG_OUTPUT}" PARENT_SCOPE)
endfunction()
