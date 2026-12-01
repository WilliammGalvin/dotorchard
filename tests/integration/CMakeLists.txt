orchard_add_tests(orchard_integration_tests
  SOURCES pipeline_test.cpp load_test.cpp roundtrip_test.cpp)

if(TARGET orchard_dot_example)
  add_test(NAME orchard_dot_cli_success
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/example/cherry.schema.orchard
            ${PROJECT_SOURCE_DIR}/example/cherry.orchard)

  add_test(NAME orchard_dot_cli_check
    COMMAND $<TARGET_FILE:orchard_dot_example> --check
            ${PROJECT_SOURCE_DIR}/example/cherry.schema.orchard
            ${PROJECT_SOURCE_DIR}/example/cherry.orchard)

  add_test(NAME orchard_dot_cli_failure
    COMMAND $<TARGET_FILE:orchard_dot_example>
            ${PROJECT_SOURCE_DIR}/example/cherry.schema.orchard
            ${CMAKE_CURRENT_SOURCE_DIR}/invalid_document.orchard)
  set_tests_properties(orchard_dot_cli_failure PROPERTIES
    WILL_FAIL TRUE)
endif()
