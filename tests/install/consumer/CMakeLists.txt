cmake_minimum_required(VERSION 3.23)

project(orchard_consumer LANGUAGES CXX)

find_package(orchard-dot CONFIG REQUIRED)

add_executable(orchard_consumer main.cpp)
target_link_libraries(orchard_consumer PRIVATE orchard::dot)
target_compile_features(orchard_consumer PRIVATE cxx_std_23)
set_target_properties(orchard_consumer PROPERTIES CXX_EXTENSIONS OFF)
