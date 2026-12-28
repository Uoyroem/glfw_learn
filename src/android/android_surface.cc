#include "android/android_surface.h"

#include <stdexcept>

namespace glfw_learn::adapters {

AndroidVulkanSurface::AndroidVulkanSurface(ANativeWindow* window)
    : window_(window) {}

std::vector<const char*> AndroidVulkanSurface::InstanceExtensions() const {
  return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
}

void AndroidVulkanSurface::CreateSurface(VkInstance instance,
                                         VkSurfaceKHR* surface) const {
  VkAndroidSurfaceCreateInfoKHR info{};
  info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
  info.window = window_;
  const VkResult result =
      vkCreateAndroidSurfaceKHR(instance, &info, nullptr, surface);
  if (result != VK_SUCCESS) {
    throw std::runtime_error("Failed to create Android Vulkan surface");
  }
}

void AndroidVulkanSurface::FramebufferSize(int& width, int& height) const {
  width = ANativeWindow_getWidth(window_);
  height = ANativeWindow_getHeight(window_);
}

}  // namespace glfw_learn::adapters
