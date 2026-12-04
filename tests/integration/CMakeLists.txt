orchard_add_tests(orchard_integration_tests
  SOURCES pipeline_test.cpp load_test.cpp roundtrip_test.cpp directive_load_test.cpp)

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

  add_test(NAME orchard_dot_cli_contained
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/examples/widget.orchard)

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
