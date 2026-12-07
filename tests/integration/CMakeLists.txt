orchard_add_tests(orchard_integration_tests
  SOURCES pipeline_test.cpp load_test.cpp roundtrip_test.cpp directive_load_test.cpp import_test.cpp)

if(TARGET orchard_dot_example)
  add_test(NAME orchard_dot_cli_success
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/examples/cherry.orchard)

  add_test(NAME orchard_dot_cli_check
    COMMAND $<TARGET_FILE:orchard_dot_example> --check
            ${PROJECT_SOURCE_DIR}/examples/cherry.orchard)

  add_test(NAME orchard_dot_cli_schema_directive
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/examples/vehicle.orchard)

  add_test(NAME orchard_dot_cli_no_schema
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/examples/notes.orchard)

  add_test(NAME orchard_dot_cli_missing_schema
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${CMAKE_CURRENT_SOURCE_DIR}/orphan.orchard)
  set_tests_properties(orchard_dot_cli_missing_schema PROPERTIES
    WILL_FAIL TRUE)

  add_test(NAME orchard_dot_cli_failure
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${CMAKE_CURRENT_SOURCE_DIR}/invalid_document.orchard)
  set_tests_properties(orchard_dot_cli_failure PROPERTIES
    WILL_FAIL TRUE)
endif()

if(TARGET dotorchard)
  add_test(NAME dotorchard_cli_validate_document
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${PROJECT_SOURCE_DIR}/examples/harbor/fleet.orchard)

  add_test(NAME dotorchard_cli_validate_schema
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${PROJECT_SOURCE_DIR}/examples/harbor/schemas/service.schema.orchard)

  add_test(NAME dotorchard_cli_validate_harbor_services
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${PROJECT_SOURCE_DIR}/examples/harbor/services/auth.orchard)

  add_test(NAME dotorchard_cli_validate_harbor_api
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${PROJECT_SOURCE_DIR}/examples/harbor/services/api.orchard)

  add_test(NAME dotorchard_cli_validate_failure
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${CMAKE_CURRENT_SOURCE_DIR}/invalid_document.orchard)
  set_tests_properties(dotorchard_cli_validate_failure PROPERTIES
    WILL_FAIL TRUE)

  add_test(NAME dotorchard_cli_validate_bad_schema
    COMMAND $<TARGET_FILE:dotorchard> validate
            ${CMAKE_CURRENT_SOURCE_DIR}/invalid_schema.schema.orchard)
  set_tests_properties(dotorchard_cli_validate_bad_schema PROPERTIES
    WILL_FAIL TRUE)

  add_test(NAME dotorchard_cli_validate_verbose
    COMMAND $<TARGET_FILE:dotorchard> validate --verbose
            ${PROJECT_SOURCE_DIR}/examples/cherry.orchard)
  set_tests_properties(dotorchard_cli_validate_verbose PROPERTIES
    PASS_REGULAR_EXPRESSION "cherry\\.orchard")

  add_test(NAME dotorchard_cli_validate_stdin_verbose
    COMMAND ${CMAKE_COMMAND}
            -DDOTORCHARD=$<TARGET_FILE:dotorchard>
            -DDOCUMENT=${PROJECT_SOURCE_DIR}/examples/notes.orchard
            -P ${CMAKE_CURRENT_SOURCE_DIR}/stdin_verbose.cmake)
  set_tests_properties(dotorchard_cli_validate_stdin_verbose PROPERTIES
    PASS_REGULAR_EXPRESSION "<stdin>")

  add_test(NAME dotorchard_cli_validate_verbose_schema
    COMMAND $<TARGET_FILE:dotorchard> validate -v
            ${PROJECT_SOURCE_DIR}/examples/harbor/schemas/service.schema.orchard)
  set_tests_properties(dotorchard_cli_validate_verbose_schema PROPERTIES
    PASS_REGULAR_EXPRESSION "valid schema")

  add_test(NAME dotorchard_cli_validate_recursive
    COMMAND $<TARGET_FILE:dotorchard> validate -r
            ${PROJECT_SOURCE_DIR}/examples/harbor)
  set_tests_properties(dotorchard_cli_validate_recursive PROPERTIES
    PASS_REGULAR_EXPRESSION "6 files validated")

  add_test(NAME dotorchard_cli_validate_recursive_levels
    COMMAND $<TARGET_FILE:dotorchard> validate -r -l 1
            ${PROJECT_SOURCE_DIR}/examples/harbor)
  set_tests_properties(dotorchard_cli_validate_recursive_levels PROPERTIES
    PASS_REGULAR_EXPRESSION "1 file validated")

  add_test(NAME dotorchard_cli_validate_recursive_verbose
    COMMAND $<TARGET_FILE:dotorchard> validate -r -v
            ${PROJECT_SOURCE_DIR}/examples/harbor)
  set_tests_properties(dotorchard_cli_validate_recursive_verbose PROPERTIES
    PASS_REGULAR_EXPRESSION "fleet.orchard")

  add_test(NAME dotorchard_cli_validate_combined_flags
    COMMAND $<TARGET_FILE:dotorchard> validate -rvl 1
            ${PROJECT_SOURCE_DIR}/examples/harbor)
  set_tests_properties(dotorchard_cli_validate_combined_flags PROPERTIES
    PASS_REGULAR_EXPRESSION "1 file validated")

  add_test(NAME dotorchard_cli_validate_recursive_failure
    COMMAND $<TARGET_FILE:dotorchard> validate -r
            ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(dotorchard_cli_validate_recursive_failure PROPERTIES
    WILL_FAIL TRUE)

  add_test(NAME dotorchard_cli_gen_smoke
    COMMAND $<TARGET_FILE:dotorchard> gen --name project
            ${PROJECT_SOURCE_DIR}/tests/schema/project.schema.orchard)
  set_tests_properties(dotorchard_cli_gen_smoke PROPERTIES
    PASS_REGULAR_EXPRESSION "struct project")

  add_test(NAME dotorchard_cli_gen_nested_output
    COMMAND $<TARGET_FILE:dotorchard> gen
            -o ${CMAKE_CURRENT_BINARY_DIR}/cli-gen-nested/cherry.hpp
            ${PROJECT_SOURCE_DIR}/examples/cherry.schema.orchard)
endif()
