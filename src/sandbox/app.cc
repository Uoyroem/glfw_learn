#include "glfw_learn/sandbox/app.h"

#include <memory>
#include <stdexcept>

#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/adapters/render/gl_section_cache.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/sandbox/glfw_host.h"
#include "glfw_learn/sandbox/session.h"

#if defined(GLFW_LEARN_HAS_VULKAN)
#include "glfw_learn/adapters/render/glfw_vulkan_surface.h"
#include "glfw_learn/adapters/render/vulkan_section_cache.h"
#endif

namespace glfw_learn::sandbox {

App::App(std::filesystem::path resources, adapters::GraphicsApi api)
    : resources_(std::move(resources)), api_(api) {}

void App::Run() {
  adapters::GlfwWindow window("glfw_learn", 1280, 720, api_);
  adapters::ResourceLoader resources(resources_);
  adapters::MemoryWorldStore store;
  adapters::SectionIndex sections;
  adapters::NaiveMesher mesher;

  application::IRenderer* renderer = nullptr;
  std::unique_ptr<adapters::GlSectionCache> gl_gpu;
#if defined(GLFW_LEARN_HAS_VULKAN)
  std::unique_ptr<adapters::GlfwVulkanSurface> vk_surface;
  std::unique_ptr<adapters::VulkanSectionCache> vk_gpu;
#endif

  if (api_ == adapters::GraphicsApi::Vulkan) {
#if defined(GLFW_LEARN_HAS_VULKAN)
    vk_surface = std::make_unique<adapters::GlfwVulkanSurface>(window.Handle());
    vk_gpu = std::make_unique<adapters::VulkanSectionCache>(*vk_surface, resources);
    renderer = vk_gpu.get();
#else
    throw std::runtime_error("Vulkan adapter was not built");
#endif
  } else {
    gl_gpu = std::make_unique<adapters::GlSectionCache>(window.Handle(), resources);
    renderer = gl_gpu.get();
  }

  application::IGpuCache& gpu =
      api_ == adapters::GraphicsApi::Vulkan
#if defined(GLFW_LEARN_HAS_VULKAN)
          ? static_cast<application::IGpuCache&>(*vk_gpu)
#else
          ? static_cast<application::IGpuCache&>(*gl_gpu)
#endif
          : static_cast<application::IGpuCache&>(*gl_gpu);

  GlfwSessionHost host(window);
  RunSession(store, sections, mesher, gpu, *renderer, host);
}

}  // namespace glfw_learn::sandbox
