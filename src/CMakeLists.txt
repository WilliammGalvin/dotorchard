target_sources(orchard_dot PRIVATE load.cpp pipeline.cpp)

target_include_directories(orchard_dot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(base)
add_subdirectory(model)
add_subdirectory(schema)
add_subdirectory(syntax)
