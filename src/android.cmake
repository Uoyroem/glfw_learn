find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)

set(GLFW_LEARN_ANDROID_ASSETS "${CMAKE_BINARY_DIR}/apk-assets")
set(GLFW_LEARN_SPV_DIR "${GLFW_LEARN_ANDROID_ASSETS}/shaders")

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
  COMMENT "Compile Android Vulkan shaders")

add_custom_target(glfw_learn_android_shaders DEPENDS
  "${GLFW_LEARN_SPV_DIR}/voxel.vert.spv"
  "${GLFW_LEARN_SPV_DIR}/voxel.frag.spv"
  "${GLFW_LEARN_SPV_DIR}/hud.vert.spv"
  "${GLFW_LEARN_SPV_DIR}/hud.frag.spv")

add_library(glfw_learn SHARED
  domain/world.cc
  domain/systems.cc
  domain/light.cc
  domain/light_cache.cc
  application/usecases.cc
  application/fixed_step.cc
  application/push_machine.cc
  application/world_snapshot.cc
  application/physics_runtime.cc
  application/mesh_runtime.cc
  application/presentation_runtime.cc
  adapters/sections/section_index.cc
  adapters/mesh/naive_mesher.cc
  adapters/platform/resource_loader.cc
  adapters/platform/touch_controls.cc
  ui/menu.cc
  ui/font.cc
  ui/draw.cc
  ui/icon.cc
  ui/widgets.cc
  adapters/render/vulkan_section_cache.cc
  android/android_surface.cc
  android/android_host.cc
  android/main.cc
  sandbox/camera.cc
  sandbox/fps_meter.cc
  sandbox/session.cc
  "${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c")

target_include_directories(glfw_learn PRIVATE
  "${CMAKE_SOURCE_DIR}/include"
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/vendors/glm"
  "${CMAKE_SOURCE_DIR}/vendors/entt/src"
  "${ANDROID_NDK}/sources/android/native_app_glue")
set_target_properties(glfw_learn PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
target_compile_definitions(glfw_learn PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
target_compile_options(glfw_learn PRIVATE -fexceptions -frtti)
target_link_libraries(glfw_learn PRIVATE android log vulkan)
target_link_options(glfw_learn PRIVATE -u ANativeActivity_onCreate)
set_target_properties(glfw_learn PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/${ANDROID_ABI}")
add_dependencies(glfw_learn glfw_learn_android_shaders)
