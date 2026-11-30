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
endif()
