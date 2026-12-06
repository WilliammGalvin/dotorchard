add_executable(orchard_dot_lsp main.cpp json.cpp server.cpp)
target_link_libraries(orchard_dot_lsp PRIVATE orchard::dot)
target_compile_features(orchard_dot_lsp PRIVATE cxx_std_23)
set_target_properties(orchard_dot_lsp PROPERTIES
  OUTPUT_NAME orchard-dot-lsp
  CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(orchard_dot_lsp PRIVATE /W4 /permissive-)
else()
  target_compile_options(orchard_dot_lsp PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(ORCHARD_DOT_INSTALL)
  install(TARGETS orchard_dot_lsp
    EXPORT orchard-dot-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
