#pragma once

#include <vector>

#include <vulkan/vulkan.h>

namespace glfw_learn::adapters {

class IVulkanSurface {
 public:
  virtual ~IVulkanSurface() = default;
  virtual std::vector<const char*> InstanceExtensions() const = 0;
  virtual void CreateSurface(VkInstance instance, VkSurfaceKHR* surface) const = 0;
  virtual void FramebufferSize(int& width, int& height) const = 0;
};

}  // namespace glfw_learn::adapters
