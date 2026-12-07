# Feeds DOCUMENT to `dotorchard validate -v -` and prints its output so the
# test's PASS_REGULAR_EXPRESSION can check the stdin status line.
execute_process(
  COMMAND "${DOTORCHARD}" validate -v -
  INPUT_FILE "${DOCUMENT}"
  OUTPUT_VARIABLE output
  ERROR_VARIABLE errors
  RESULT_VARIABLE result)

if(NOT result EQUAL 0)
  message(FATAL_ERROR "dotorchard validate -v - failed (${result}):\n${errors}")
endif()

message("${output}")
