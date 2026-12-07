add_library(orchard_lsp STATIC server.cpp json.cpp)
target_link_libraries(orchard_lsp PUBLIC orchard::dot)
target_include_directories(orchard_lsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(orchard_lsp PUBLIC cxx_std_23)
set_target_properties(orchard_lsp PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(orchard_lsp PRIVATE /W4 /permissive-)
else()
  target_compile_options(orchard_lsp PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion)
endif()
