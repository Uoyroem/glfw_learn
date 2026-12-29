cmake_minimum_required(VERSION 3.24)

project(glfw_learn LANGUAGES C CXX)

if(ANDROID)
  add_subdirectory(src)
  return()
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${glfw_learn_BINARY_DIR}/bin")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)

find_package(OpenGL REQUIRED)
find_package(Vulkan QUIET)
find_program(GLSLANG_VALIDATOR glslangValidator)

add_subdirectory(vendors/glfw)
add_subdirectory(vendors/glad/cmake)
add_subdirectory(vendors/glm)
add_subdirectory(vendors/entt)
glad_add_library(glad API gl:core=4.2)

add_subdirectory(src)

enable_testing()
add_subdirectory(tests)
