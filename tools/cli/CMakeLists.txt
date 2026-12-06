add_executable(orchard main.cpp)
target_link_libraries(orchard PRIVATE orchard::dot orchard_codegen)
target_compile_features(orchard PRIVATE cxx_std_23)
set_target_properties(orchard PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(orchard PRIVATE /W4 /permissive-)
else()
  target_compile_options(orchard PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(ORCHARD_DOT_INSTALL)
  install(TARGETS orchard
    EXPORT orchard-dot-targets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
