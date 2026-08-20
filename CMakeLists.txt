cmake_minimum_required(VERSION 3.16)

project(ScapRewrite VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

enable_testing()

add_subdirectory(src/scap_core)
add_subdirectory(src/scap_cli)
add_subdirectory(src/scap_app)
add_subdirectory(tests)
