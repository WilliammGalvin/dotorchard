add_library(orchard_codegen STATIC generator.cpp)
target_link_libraries(orchard_codegen PUBLIC orchard::dot)
target_include_directories(orchard_codegen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(orchard_codegen PUBLIC cxx_std_23)
set_target_properties(orchard_codegen PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(orchard_codegen PRIVATE /W4 /permissive-)
else()
  target_compile_options(orchard_codegen PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()
