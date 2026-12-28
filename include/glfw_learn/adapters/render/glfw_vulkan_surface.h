#pragma once

#include "glfw_learn/adapters/render/vulkan_surface.h"

struct GLFWwindow;

namespace glfw_learn::adapters {

class GlfwVulkanSurface final : public IVulkanSurface {
 public:
  explicit GlfwVulkanSurface(GLFWwindow* window);

  std::vector<const char*> InstanceExtensions() const override;
  void CreateSurface(VkInstance instance, VkSurfaceKHR* surface) const override;
  void FramebufferSize(int& width, int& height) const override;

 private:
  GLFWwindow* window_ = nullptr;
};

}  // namespace glfw_learn::adapters
