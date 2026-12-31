if(ANDROID)
  include("${CMAKE_CURRENT_LIST_DIR}/android.cmake")
  return()
endif()

add_library(glfw_learn_domain
  domain/world.cc
  domain/systems.cc
  domain/light.cc
  domain/light_cache.cc)
target_include_directories(glfw_learn_domain PUBLIC
  "${CMAKE_SOURCE_DIR}/include")
target_include_directories(glfw_learn_domain PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(glfw_learn_domain PRIVATE EnTT::EnTT)

find_package(Threads REQUIRED)

add_library(glfw_learn_application
  application/usecases.cc
  application/fixed_step.cc
  application/push_machine.cc
  application/world_snapshot.cc
  application/physics_runtime.cc
  application/mesh_runtime.cc
  application/presentation_runtime.cc)
target_link_libraries(glfw_learn_application PUBLIC glfw_learn_domain
                                                   Threads::Threads)

add_library(glfw_learn_ui
  ui/menu.cc
  ui/font.cc
  ui/draw.cc
  ui/icon.cc
  ui/widgets.cc)
target_include_directories(glfw_learn_ui PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(glfw_learn_ui PUBLIC glfw_learn_application)

add_library(glfw_learn_adapters
  adapters/sections/section_index.cc
  adapters/mesh/naive_mesher.cc
  adapters/platform/resource_loader.cc
  adapters/platform/touch_controls.cc
  adapters/platform/glfw_window.cc
  adapters/render/gl_section_cache.cc)
target_compile_definitions(glfw_learn_adapters PUBLIC GLFW_LEARN_HAS_OPENGL)
target_link_libraries(glfw_learn_adapters PUBLIC
  glfw_learn_application
  glm
  glad
  glfw
  OpenGL::GL)

if(Vulkan_FOUND AND GLSLANG_VALIDATOR)
  target_sources(glfw_learn_adapters PRIVATE
    adapters/render/vulkan_section_cache.cc
    adapters/render/glfw_vulkan_surface.cc)
  target_compile_definitions(glfw_learn_adapters PUBLIC GLFW_LEARN_HAS_VULKAN)
  target_link_libraries(glfw_learn_adapters PUBLIC Vulkan::Vulkan)

  set(GLFW_LEARN_SPV_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/shaders")
  add_custom_command(
    OUTPUT
      "${GLFW_LEARN_SPV_DIR}/voxel.vert.spv"
      "${GLFW_LEARN_SPV_DIR}/voxel.frag.spv"
      "${GLFW_LEARN_SPV_DIR}/hud.vert.spv"
      "${GLFW_LEARN_SPV_DIR}/hud.frag.spv"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GLFW_LEARN_SPV_DIR}"
    COMMAND ${GLSLANG_VALIDATOR} -V
            "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/voxel.vert"
            -o "${GLFW_LEARN_SPV_DIR}/voxel.vert.spv"
    COMMAND ${GLSLANG_VALIDATOR} -V
            "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/voxel.frag"
            -o "${GLFW_LEARN_SPV_DIR}/voxel.frag.spv"
    COMMAND ${GLSLANG_VALIDATOR} -V
            "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/hud.vert"
            -o "${GLFW_LEARN_SPV_DIR}/hud.vert.spv"
    COMMAND ${GLSLANG_VALIDATOR} -V
            "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/hud.frag"
            -o "${GLFW_LEARN_SPV_DIR}/hud.frag.spv"
    DEPENDS
      "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/voxel.vert"
      "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/voxel.frag"
      "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/hud.vert"
      "${CMAKE_SOURCE_DIR}/resources/shaders/vulkan/hud.frag"
    COMMENT "Compile Vulkan voxel shaders")
  add_custom_target(glfw_learn_vulkan_shaders DEPENDS
    "${GLFW_LEARN_SPV_DIR}/voxel.vert.spv"
    "${GLFW_LEARN_SPV_DIR}/voxel.frag.spv"
    "${GLFW_LEARN_SPV_DIR}/hud.vert.spv"
    "${GLFW_LEARN_SPV_DIR}/hud.frag.spv")
endif()

add_executable(glfw_learn
  sandbox/main.cc
  sandbox/app.cc
  sandbox/camera.cc
  sandbox/fps_meter.cc
  sandbox/session.cc
  sandbox/glfw_host.cc)
target_link_libraries(glfw_learn PRIVATE glfw_learn_adapters glfw_learn_ui)

add_custom_command(
  TARGET glfw_learn POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/resources"
          "$<TARGET_FILE_DIR:glfw_learn>/resources")

if(TARGET glfw_learn_vulkan_shaders)
  add_dependencies(glfw_learn glfw_learn_vulkan_shaders)
  add_custom_command(
    TARGET glfw_learn POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/shaders/voxel.vert.spv"
            "$<TARGET_FILE_DIR:glfw_learn>/resources/shaders/voxel.vert.spv"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/shaders/voxel.frag.spv"
            "$<TARGET_FILE_DIR:glfw_learn>/resources/shaders/voxel.frag.spv"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/shaders/hud.vert.spv"
            "$<TARGET_FILE_DIR:glfw_learn>/resources/shaders/hud.vert.spv"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/resources/shaders/hud.frag.spv"
            "$<TARGET_FILE_DIR:glfw_learn>/resources/shaders/hud.frag.spv")
endif()
