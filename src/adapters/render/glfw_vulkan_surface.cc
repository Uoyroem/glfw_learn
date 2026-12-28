#include "glfw_learn/adapters/render/glfw_vulkan_surface.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cstdint>
#include <stdexcept>

namespace glfw_learn::adapters {

GlfwVulkanSurface::GlfwVulkanSurface(GLFWwindow* window) : window_(window) {}

std::vector<const char*> GlfwVulkanSurface::InstanceExtensions() const {
  std::uint32_t count = 0;
  const char** extensions = glfwGetRequiredInstanceExtensions(&count);
  if (extensions == nullptr || count == 0) {
    throw std::runtime_error("GLFW did not return Vulkan instance extensions");
  }
  return std::vector<const char*>(extensions, extensions + count);
}

void GlfwVulkanSurface::CreateSurface(VkInstance instance,
                                      VkSurfaceKHR* surface) const {
  const VkResult result =
      glfwCreateWindowSurface(instance, window_, nullptr, surface);
  if (result != VK_SUCCESS) {
    throw std::runtime_error("Failed to create Vulkan window surface");
  }
}

void GlfwVulkanSurface::FramebufferSize(int& width, int& height) const {
  glfwGetFramebufferSize(window_, &width, &height);
}

}  // namespace glfw_learn::adapters
