orchard_add_tests(orchard_codegen_tests
  SOURCES generator_test.cpp)
target_link_libraries(orchard_codegen_tests PRIVATE orchard_codegen)

if(TARGET orchard_dot_gen)
  add_test(NAME orchard_dot_gen_smoke
    COMMAND $<TARGET_FILE:orchard_dot_gen>
            --name project
            ${PROJECT_SOURCE_DIR}/tests/schema/project.schema.orchard)
  set_tests_properties(orchard_dot_gen_smoke PROPERTIES
    PASS_REGULAR_EXPRESSION "struct project")

  set(generated_cherry_header
    ${CMAKE_CURRENT_BINARY_DIR}/cherry_model.hpp)

  add_custom_command(
    OUTPUT ${generated_cherry_header}
    COMMAND $<TARGET_FILE:orchard_dot_gen>
            ${PROJECT_SOURCE_DIR}/examples/cherry.schema.orchard
            --name cherry
            --namespace generated
            --output ${generated_cherry_header}
    DEPENDS orchard_dot_gen
            ${PROJECT_SOURCE_DIR}/examples/cherry.schema.orchard
    VERBATIM)

  add_custom_target(orchard_generated_cherry
    DEPENDS ${generated_cherry_header})

  add_executable(orchard_codegen_consumer consumer.cpp)
  add_dependencies(orchard_codegen_consumer orchard_generated_cherry)
  target_include_directories(orchard_codegen_consumer PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR})
  target_link_libraries(orchard_codegen_consumer PRIVATE orchard::dot)
  target_compile_features(orchard_codegen_consumer PRIVATE cxx_std_23)
  set_target_properties(orchard_codegen_consumer PROPERTIES
    CXX_EXTENSIONS OFF)

  if(MSVC)
    target_compile_options(orchard_codegen_consumer PRIVATE /W4 /permissive-)
  else()
    target_compile_options(orchard_codegen_consumer PRIVATE
      -Wall -Wextra -Wpedantic -Wconversion)
  endif()

  add_test(NAME orchard_codegen_compile_test
    COMMAND orchard_codegen_consumer
            ${PROJECT_SOURCE_DIR}/examples/cherry.schema.orchard
            ${PROJECT_SOURCE_DIR}/examples/cherry.orchard)
endif()
