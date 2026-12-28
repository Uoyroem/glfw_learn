#pragma once

#include <android/native_window.h>

#include "glfw_learn/adapters/render/vulkan_surface.h"

namespace glfw_learn::adapters {

class AndroidVulkanSurface final : public IVulkanSurface {
 public:
  explicit AndroidVulkanSurface(ANativeWindow* window);

  std::vector<const char*> InstanceExtensions() const override;
  void CreateSurface(VkInstance instance, VkSurfaceKHR* surface) const override;
  void FramebufferSize(int& width, int& height) const override;

 private:
  ANativeWindow* window_ = nullptr;
};

}  // namespace glfw_learn::adapters
