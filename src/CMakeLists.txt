add_library(glfw_learn_domain
  domain/world.cc)
target_include_directories(glfw_learn_domain PUBLIC
  "${CMAKE_SOURCE_DIR}/include")

add_library(glfw_learn_application
  application/usecases.cc)
target_link_libraries(glfw_learn_application PUBLIC glfw_learn_domain)

add_library(glfw_learn_adapters
  adapters/sections/section_index.cc
  adapters/mesh/naive_mesher.cc
  adapters/platform/resource_loader.cc
  adapters/platform/glfw_window.cc
  adapters/render/gl_section_cache.cc)
target_link_libraries(glfw_learn_adapters PUBLIC
  glfw_learn_application
  glm
  glad
  glfw
  OpenGL::GL)

add_executable(glfw_learn
  sandbox/main.cc
  sandbox/app.cc
  sandbox/camera.cc)
target_link_libraries(glfw_learn PRIVATE glfw_learn_adapters)

add_custom_command(
  TARGET glfw_learn POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/resources"
          "$<TARGET_FILE_DIR:glfw_learn>/resources")
