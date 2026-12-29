#include "glfw_learn/adapters/render/vulkan_section_cache.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace glfw_learn::adapters {
namespace {

void Check(VkResult result, const char* message) {
  if (result != VK_SUCCESS) {
    throw std::runtime_error(message);
  }
}

constexpr std::uint64_t kVulkanWaitNs = 100000000ull;

std::vector<char> ReadBinary(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file) {
    throw std::runtime_error("Failed to open SPIR-V: " + path.string());
  }
  const auto size = static_cast<std::size_t>(file.tellg());
  std::vector<char> bytes(size);
  file.seekg(0);
  file.read(bytes.data(), static_cast<std::streamsize>(size));
  return bytes;
}

}  // namespace

VulkanSectionCache::VulkanSectionCache(const IVulkanSurface& surface,
                                       const ResourceLoader& resources)
    : window_surface_(&surface), resources_(&resources) {
  CreateInstance();
  CreateSurface();
  PickPhysicalDevice();
  CreateDevice();
  if (!CreateSwapchain()) {
    throw std::runtime_error("Vulkan surface has a zero extent");
  }
  depth_format_ = FindDepthFormat();
  CreateRenderPass();
  CreateDepthResources();
  CreateFramebuffers();
  CreatePipeline();
  CreateHudPipeline();
  CreateCommands();
  CreateSync();
}

VulkanSectionCache::~VulkanSectionCache() {
  if (device_ != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(device_);
    FlushRetiredBuffers();
    for (auto& [_, section] : sections_) {
      DestroyBuffer(section.vertices);
      DestroyBuffer(section.indices);
    }
    if (in_flight_ != VK_NULL_HANDLE) {
      vkDestroyFence(device_, in_flight_, nullptr);
    }
    if (render_finished_ != VK_NULL_HANDLE) {
      vkDestroySemaphore(device_, render_finished_, nullptr);
    }
    if (image_available_ != VK_NULL_HANDLE) {
      vkDestroySemaphore(device_, image_available_, nullptr);
    }
    if (command_pool_ != VK_NULL_HANDLE) {
      vkDestroyCommandPool(device_, command_pool_, nullptr);
    }
    DestroyBuffer(overlay_vertices_);
    if (hud_pipeline_ != VK_NULL_HANDLE) {
      vkDestroyPipeline(device_, hud_pipeline_, nullptr);
    }
    if (hud_layout_ != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device_, hud_layout_, nullptr);
    }
    if (pipeline_ != VK_NULL_HANDLE) {
      vkDestroyPipeline(device_, pipeline_, nullptr);
    }
    if (pipeline_layout_ != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
    }
    DestroySwapchain();
    if (render_pass_ != VK_NULL_HANDLE) {
      vkDestroyRenderPass(device_, render_pass_, nullptr);
    }
    vkDestroyDevice(device_, nullptr);
  }
  if (surface_ != VK_NULL_HANDLE) {
    vkDestroySurfaceKHR(instance_, surface_, nullptr);
  }
  if (instance_ != VK_NULL_HANDLE) {
    vkDestroyInstance(instance_, nullptr);
  }
}

void VulkanSectionCache::Upload(application::SectionId id,
                                const application::SectionMesh& mesh) {
  GpuSection& section = sections_[id];
  section.index_count = static_cast<std::uint32_t>(mesh.indices.size());
  if (mesh.vertices.empty() || mesh.indices.empty()) {
    section.index_count = 0;
    RetireBuffer(section.vertices);
    RetireBuffer(section.indices);
    return;
  }

  WriteBuffer(section.vertices,
              sizeof(application::MeshVertex) * mesh.vertices.size(),
              VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, mesh.vertices.data());
  WriteBuffer(section.indices, sizeof(std::uint32_t) * mesh.indices.size(),
              VK_BUFFER_USAGE_INDEX_BUFFER_BIT, mesh.indices.data());
}

void VulkanSectionCache::NoteSurfaceResult(VkResult result) {
  if (result == VK_ERROR_OUT_OF_DATE_KHR) {
    swapchain_dirty_ = true;
    suboptimal_ignored_ = false;
  } else if (result == VK_SUBOPTIMAL_KHR && !suboptimal_ignored_) {
    swapchain_dirty_ = true;
    suboptimal_ignored_ = true;
  }
}

bool VulkanSectionCache::BeginFrame() {
  if (frame_open_) {
    return false;
  }
  if (swapchain_ != VK_NULL_HANDLE) {
    const VkResult waited =
        vkWaitForFences(device_, 1, &in_flight_, VK_TRUE, kVulkanWaitNs);
    if (waited == VK_TIMEOUT) {
      return false;
    }
    Check(waited, "Failed to wait for Vulkan frame fence");
    FlushRetiredBuffers();
  }
  if (swapchain_ == VK_NULL_HANDLE || swapchain_dirty_) {
    if (!RecreateSwapchain()) {
      return false;
    }
  }
  DestroyBuffer(overlay_vertices_);

  const VkResult acquired =
      vkAcquireNextImageKHR(device_, swapchain_, kVulkanWaitNs,
                            image_available_, VK_NULL_HANDLE, &image_index_);
  if (acquired == VK_TIMEOUT) {
    return false;
  }
  if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
    NoteSurfaceResult(acquired);
    return false;
  }
  if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
    Check(acquired, "Failed to acquire Vulkan swapchain image");
  }
  NoteSurfaceResult(acquired);
  Check(vkResetCommandBuffer(command_buffer_, 0),
        "Failed to reset Vulkan command buffer");

  VkCommandBufferBeginInfo begin{};
  begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  Check(vkBeginCommandBuffer(command_buffer_, &begin),
        "Failed to begin Vulkan command buffer");

  VkClearValue clears[2]{};
  clears[0].color = {{0.08f, 0.09f, 0.11f, 1.0f}};
  clears[1].depthStencil = {1.0f, 0};

  VkRenderPassBeginInfo pass{};
  pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  pass.renderPass = render_pass_;
  pass.framebuffer = framebuffers_[image_index_];
  pass.renderArea.extent = swapchain_extent_;
  pass.clearValueCount = 2;
  pass.pClearValues = clears;
  vkCmdBeginRenderPass(command_buffer_, &pass, VK_SUBPASS_CONTENTS_INLINE);

  VkViewport viewport{};
  viewport.x = 0.0f;
  viewport.width = static_cast<float>(swapchain_extent_.width);
  if (maintenance1_) {
    viewport.y = static_cast<float>(swapchain_extent_.height);
    viewport.height = -static_cast<float>(swapchain_extent_.height);
  } else {
    viewport.y = 0.0f;
    viewport.height = static_cast<float>(swapchain_extent_.height);
  }
  viewport.minDepth = 0.0f;
  viewport.maxDepth = 1.0f;
  vkCmdSetViewport(command_buffer_, 0, 1, &viewport);

  VkRect2D scissor{};
  scissor.extent = swapchain_extent_;
  vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
  vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    pipeline_);
  frame_open_ = true;
  return true;
}

void VulkanSectionCache::Draw(const application::Mat4& view_projection) {
  application::Mat4 matrix = view_projection;
  if (!maintenance1_) {
    matrix.m[1] = -matrix.m[1];
    matrix.m[5] = -matrix.m[5];
    matrix.m[9] = -matrix.m[9];
    matrix.m[13] = -matrix.m[13];
  }
  vkCmdPushConstants(command_buffer_, pipeline_layout_,
                     VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(matrix.m), matrix.m);

  for (const auto& [_, section] : sections_) {
    if (section.index_count == 0) {
      continue;
    }
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(command_buffer_, 0, 1, &section.vertices.handle,
                           &offset);
    vkCmdBindIndexBuffer(command_buffer_, section.indices.handle, 0,
                         VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(command_buffer_, section.index_count, 1, 0, 0, 0);
  }
}

void VulkanSectionCache::DrawOverlay(
    const std::vector<application::HudRect>& rects) {
  if (rects.empty() || hud_pipeline_ == VK_NULL_HANDLE) {
    return;
  }

  struct HudVertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
  };
  std::vector<HudVertex> vertices;
  vertices.reserve(rects.size() * 6);
  for (const application::HudRect& rect : rects) {
    const float x0 = rect.x * 2.0f - 1.0f;
    const float x1 = (rect.x + rect.w) * 2.0f - 1.0f;
    const float y_top = rect.y * 2.0f - 1.0f;
    const float y_bottom = (rect.y + rect.h) * 2.0f - 1.0f;
    const float y0 = maintenance1_ ? -y_top : y_top;
    const float y1 = maintenance1_ ? -y_bottom : y_bottom;
    const HudVertex corners[4] = {
        {x0, y0, rect.r, rect.g, rect.b, rect.a},
        {x1, y0, rect.r, rect.g, rect.b, rect.a},
        {x1, y1, rect.r, rect.g, rect.b, rect.a},
        {x0, y1, rect.r, rect.g, rect.b, rect.a},
    };
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int index : order) {
      vertices.push_back(corners[index]);
    }
  }

  overlay_vertices_ =
      CreateBuffer(sizeof(HudVertex) * vertices.size(),
                   VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data());
  vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    hud_pipeline_);
  const VkDeviceSize offset = 0;
  vkCmdBindVertexBuffers(command_buffer_, 0, 1, &overlay_vertices_.handle,
                         &offset);
  vkCmdDraw(command_buffer_, static_cast<std::uint32_t>(vertices.size()), 1, 0,
            0);
}

void VulkanSectionCache::EndFrame() {
  if (!frame_open_) {
    return;
  }
  frame_open_ = false;
  vkCmdEndRenderPass(command_buffer_);
  Check(vkEndCommandBuffer(command_buffer_),
        "Failed to end Vulkan command buffer");

  const VkPipelineStageFlags wait_stage =
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo submit{};
  submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit.waitSemaphoreCount = 1;
  submit.pWaitSemaphores = &image_available_;
  submit.pWaitDstStageMask = &wait_stage;
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &command_buffer_;
  submit.signalSemaphoreCount = 1;
  submit.pSignalSemaphores = &render_finished_;
  Check(vkResetFences(device_, 1, &in_flight_),
        "Failed to reset Vulkan frame fence");
  Check(vkQueueSubmit(graphics_queue_, 1, &submit, in_flight_),
        "Failed to submit Vulkan command buffer");

  VkPresentInfoKHR present{};
  present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  present.waitSemaphoreCount = 1;
  present.pWaitSemaphores = &render_finished_;
  present.swapchainCount = 1;
  present.pSwapchains = &swapchain_;
  present.pImageIndices = &image_index_;
  const VkResult presented = vkQueuePresentKHR(present_queue_, &present);
  if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
    NoteSurfaceResult(presented);
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "glfw_learn",
                        "swapchain present result %d",
                        static_cast<int>(presented));
#endif
    return;
  }
  Check(presented, "Failed to present Vulkan swapchain image");
}

void VulkanSectionCache::CreateInstance() {
  const std::vector<const char*> extensions =
      window_surface_->InstanceExtensions();
  if (extensions.empty()) {
    throw std::runtime_error("Vulkan surface reported no instance extensions");
  }

  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "glfw_learn";
  app.apiVersion = VK_API_VERSION_1_0;

  VkInstanceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
  info.ppEnabledExtensionNames = extensions.data();
  Check(vkCreateInstance(&info, nullptr, &instance_),
        "Failed to create Vulkan instance");
}

void VulkanSectionCache::CreateSurface() {
  window_surface_->CreateSurface(instance_, &surface_);
}

void VulkanSectionCache::PickPhysicalDevice() {
  std::uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  if (count == 0) {
    throw std::runtime_error("No Vulkan physical device found");
  }
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(instance_, &count, devices.data());

  for (VkPhysicalDevice device : devices) {
    std::uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count,
                                             families.data());

    bool has_graphics = false;
    bool has_present = false;
    for (std::uint32_t i = 0; i < family_count; ++i) {
      if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
        graphics_family_ = i;
        has_graphics = true;
      }
      VkBool32 present = VK_FALSE;
      vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface_, &present);
      if (present) {
        present_family_ = i;
        has_present = true;
      }
    }
    if (has_graphics && has_present) {
      physical_device_ = device;
      return;
    }
  }
  throw std::runtime_error("No suitable Vulkan device found");
}

void VulkanSectionCache::CreateDevice() {
  const float priority = 1.0f;
  std::vector<VkDeviceQueueCreateInfo> queues;
  VkDeviceQueueCreateInfo graphics{};
  graphics.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  graphics.queueFamilyIndex = graphics_family_;
  graphics.queueCount = 1;
  graphics.pQueuePriorities = &priority;
  queues.push_back(graphics);
  if (present_family_ != graphics_family_) {
    VkDeviceQueueCreateInfo present = graphics;
    present.queueFamilyIndex = present_family_;
    queues.push_back(present);
  }

  std::uint32_t extension_count = 0;
  vkEnumerateDeviceExtensionProperties(physical_device_, nullptr,
                                       &extension_count, nullptr);
  std::vector<VkExtensionProperties> available(extension_count);
  vkEnumerateDeviceExtensionProperties(physical_device_, nullptr,
                                       &extension_count, available.data());
  maintenance1_ = false;
  for (const VkExtensionProperties& extension : available) {
    if (std::strcmp(extension.extensionName,
                    VK_KHR_MAINTENANCE1_EXTENSION_NAME) == 0) {
      maintenance1_ = true;
    }
  }

  std::vector<const char*> extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  if (maintenance1_) {
    extensions.push_back(VK_KHR_MAINTENANCE1_EXTENSION_NAME);
  }
  VkDeviceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  info.queueCreateInfoCount = static_cast<std::uint32_t>(queues.size());
  info.pQueueCreateInfos = queues.data();
  info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
  info.ppEnabledExtensionNames = extensions.data();
  Check(vkCreateDevice(physical_device_, &info, nullptr, &device_),
        "Failed to create Vulkan device");
  vkGetDeviceQueue(device_, graphics_family_, 0, &graphics_queue_);
  vkGetDeviceQueue(device_, present_family_, 0, &present_queue_);
}

bool VulkanSectionCache::CreateSwapchain() {
  VkSurfaceCapabilitiesKHR caps{};
  vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &caps);

  std::uint32_t format_count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_,
                                       &format_count, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(format_count);
  if (format_count == 0) {
    return false;
  }
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_,
                                       &format_count, formats.data());
  VkSurfaceFormatKHR chosen = formats.front();
  for (const VkSurfaceFormatKHR& format : formats) {
    if (format.format == VK_FORMAT_B8G8R8A8_UNORM &&
        format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
      chosen = format;
      break;
    }
  }

  int width = 0;
  int height = 0;
  window_surface_->FramebufferSize(width, height);
  swapchain_extent_.width = std::clamp(
      static_cast<std::uint32_t>(width), caps.minImageExtent.width,
      caps.maxImageExtent.width == 0 ? static_cast<std::uint32_t>(width)
                                     : caps.maxImageExtent.width);
  swapchain_extent_.height = std::clamp(
      static_cast<std::uint32_t>(height), caps.minImageExtent.height,
      caps.maxImageExtent.height == 0 ? static_cast<std::uint32_t>(height)
                                      : caps.maxImageExtent.height);
  if (caps.currentExtent.width != UINT32_MAX) {
    swapchain_extent_ = caps.currentExtent;
  }
  if (swapchain_extent_.width == 0 || swapchain_extent_.height == 0) {
    return false;
  }

  std::uint32_t image_count = caps.minImageCount + 1;
  if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) {
    image_count = caps.maxImageCount;
  }

  VkSwapchainCreateInfoKHR info{};
  info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  info.surface = surface_;
  info.minImageCount = image_count;
  info.imageFormat = chosen.format;
  info.imageColorSpace = chosen.colorSpace;
  info.imageExtent = swapchain_extent_;
  info.imageArrayLayers = 1;
  info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  const std::uint32_t families[] = {graphics_family_, present_family_};
  if (graphics_family_ != present_family_) {
    info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
    info.queueFamilyIndexCount = 2;
    info.pQueueFamilyIndices = families;
  } else {
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  }
  VkSurfaceTransformFlagBitsKHR transform = caps.currentTransform;
  if (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) {
    transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
  }
  info.preTransform = transform;

  VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  const VkCompositeAlphaFlagBitsKHR preferred_alpha[] = {
      VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
      VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
      VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
      VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
  };
  for (const VkCompositeAlphaFlagBitsKHR candidate : preferred_alpha) {
    if (caps.supportedCompositeAlpha & candidate) {
      alpha = candidate;
      break;
    }
  }
  info.compositeAlpha = alpha;
  info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
  info.clipped = VK_TRUE;
  Check(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_),
        "Failed to create Vulkan swapchain");

  swapchain_format_ = chosen.format;
  std::uint32_t actual_count = 0;
  vkGetSwapchainImagesKHR(device_, swapchain_, &actual_count, nullptr);
  swapchain_images_.resize(actual_count);
  vkGetSwapchainImagesKHR(device_, swapchain_, &actual_count,
                          swapchain_images_.data());

  swapchain_views_.resize(actual_count);
  for (std::uint32_t i = 0; i < actual_count; ++i) {
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = swapchain_images_[i];
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = swapchain_format_;
    view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view.subresourceRange.levelCount = 1;
    view.subresourceRange.layerCount = 1;
    Check(vkCreateImageView(device_, &view, nullptr, &swapchain_views_[i]),
          "Failed to create Vulkan swapchain image view");
  }
  return true;
}

bool VulkanSectionCache::RecreateSwapchain() {
  vkDeviceWaitIdle(device_);
  const VkFormat old_format = swapchain_format_;
  DestroySwapchain();
  if (!CreateSwapchain()) {
    swapchain_dirty_ = true;
    return false;
  }
  if (swapchain_format_ != old_format) {
    if (hud_pipeline_ != VK_NULL_HANDLE) {
      vkDestroyPipeline(device_, hud_pipeline_, nullptr);
      hud_pipeline_ = VK_NULL_HANDLE;
    }
    if (hud_layout_ != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device_, hud_layout_, nullptr);
      hud_layout_ = VK_NULL_HANDLE;
    }
    if (pipeline_ != VK_NULL_HANDLE) {
      vkDestroyPipeline(device_, pipeline_, nullptr);
      pipeline_ = VK_NULL_HANDLE;
    }
    if (pipeline_layout_ != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
      pipeline_layout_ = VK_NULL_HANDLE;
    }
    if (render_pass_ != VK_NULL_HANDLE) {
      vkDestroyRenderPass(device_, render_pass_, nullptr);
      render_pass_ = VK_NULL_HANDLE;
    }
    CreateRenderPass();
    CreatePipeline();
    CreateHudPipeline();
  }
  CreateDepthResources();
  CreateFramebuffers();
  swapchain_dirty_ = false;
  return true;
}

void VulkanSectionCache::CreateRenderPass() {
  VkAttachmentDescription color{};
  color.format = swapchain_format_;
  color.samples = VK_SAMPLE_COUNT_1_BIT;
  color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

  VkAttachmentDescription depth{};
  depth.format = depth_format_;
  depth.samples = VK_SAMPLE_COUNT_1_BIT;
  depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  VkAttachmentReference color_ref{};
  color_ref.attachment = 0;
  color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  VkAttachmentReference depth_ref{};
  depth_ref.attachment = 1;
  depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &color_ref;
  subpass.pDepthStencilAttachment = &depth_ref;

  VkSubpassDependency dependency{};
  dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
  dependency.dstSubpass = 0;
  dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
  dependency.dstStageMask = dependency.srcStageMask;
  dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

  const VkAttachmentDescription attachments[] = {color, depth};
  VkRenderPassCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  info.attachmentCount = 2;
  info.pAttachments = attachments;
  info.subpassCount = 1;
  info.pSubpasses = &subpass;
  info.dependencyCount = 1;
  info.pDependencies = &dependency;
  Check(vkCreateRenderPass(device_, &info, nullptr, &render_pass_),
        "Failed to create Vulkan render pass");
}

void VulkanSectionCache::CreateDepthResources() {
  VkImageCreateInfo image{};
  image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image.imageType = VK_IMAGE_TYPE_2D;
  image.format = depth_format_;
  image.extent = {swapchain_extent_.width, swapchain_extent_.height, 1};
  image.mipLevels = 1;
  image.arrayLayers = 1;
  image.samples = VK_SAMPLE_COUNT_1_BIT;
  image.tiling = VK_IMAGE_TILING_OPTIMAL;
  image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  Check(vkCreateImage(device_, &image, nullptr, &depth_image_),
        "Failed to create Vulkan depth image");

  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, depth_image_, &requirements);
  VkMemoryAllocateInfo alloc{};
  alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc.allocationSize = requirements.size;
  alloc.memoryTypeIndex = FindMemoryType(requirements.memoryTypeBits,
                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  Check(vkAllocateMemory(device_, &alloc, nullptr, &depth_memory_),
        "Failed to allocate Vulkan depth memory");
  Check(vkBindImageMemory(device_, depth_image_, depth_memory_, 0),
        "Failed to bind Vulkan depth memory");

  VkImageViewCreateInfo view{};
  view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view.image = depth_image_;
  view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view.format = depth_format_;
  view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  if (depth_format_ == VK_FORMAT_D32_SFLOAT_S8_UINT ||
      depth_format_ == VK_FORMAT_D24_UNORM_S8_UINT) {
    view.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
  }
  view.subresourceRange.levelCount = 1;
  view.subresourceRange.layerCount = 1;
  Check(vkCreateImageView(device_, &view, nullptr, &depth_view_),
        "Failed to create Vulkan depth image view");
}

void VulkanSectionCache::CreateFramebuffers() {
  framebuffers_.resize(swapchain_views_.size());
  for (std::size_t i = 0; i < swapchain_views_.size(); ++i) {
    const VkImageView attachments[] = {swapchain_views_[i], depth_view_};
    VkFramebufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    info.renderPass = render_pass_;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.width = swapchain_extent_.width;
    info.height = swapchain_extent_.height;
    info.layers = 1;
    Check(vkCreateFramebuffer(device_, &info, nullptr, &framebuffers_[i]),
          "Failed to create Vulkan framebuffer");
  }
}

void VulkanSectionCache::CreatePipeline() {
  VkShaderModule vert = LoadShader("shaders/voxel.vert.spv");
  VkShaderModule frag = LoadShader("shaders/voxel.frag.spv");

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vert;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = frag;
  stages[1].pName = "main";

  VkVertexInputBindingDescription binding{};
  binding.binding = 0;
  binding.stride = sizeof(application::MeshVertex);
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attributes[2]{};
  attributes[0].location = 0;
  attributes[0].binding = 0;
  attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[0].offset = 0;
  attributes[1].location = 1;
  attributes[1].binding = 0;
  attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
  attributes[1].offset = sizeof(float) * 3;

  VkPipelineVertexInputStateCreateInfo vertex_input{};
  vertex_input.sType =
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input.vertexBindingDescriptionCount = 1;
  vertex_input.pVertexBindingDescriptions = &binding;
  vertex_input.vertexAttributeDescriptionCount = 2;
  vertex_input.pVertexAttributeDescriptions = attributes;

  VkPipelineInputAssemblyStateCreateInfo assembly{};
  assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewport{};
  viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo raster{};
  raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_BACK_BIT;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo multisample{};
  multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineDepthStencilStateCreateInfo depth{};
  depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
  depth.depthTestEnable = VK_TRUE;
  depth.depthWriteEnable = VK_TRUE;
  depth.depthCompareOp = VK_COMPARE_OP_LESS;

  VkPipelineColorBlendAttachmentState blend_attachment{};
  blend_attachment.colorWriteMask =
      VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blend{};
  blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  blend.attachmentCount = 1;
  blend.pAttachments = &blend_attachment;

  const VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                     VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{};
  dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamics;

  VkPushConstantRange push{};
  push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  push.size = sizeof(float) * 16;

  VkPipelineLayoutCreateInfo layout{};
  layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  layout.pushConstantRangeCount = 1;
  layout.pPushConstantRanges = &push;
  Check(vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_layout_),
        "Failed to create Vulkan pipeline layout");

  VkGraphicsPipelineCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  info.stageCount = 2;
  info.pStages = stages;
  info.pVertexInputState = &vertex_input;
  info.pInputAssemblyState = &assembly;
  info.pViewportState = &viewport;
  info.pRasterizationState = &raster;
  info.pMultisampleState = &multisample;
  info.pDepthStencilState = &depth;
  info.pColorBlendState = &blend;
  info.pDynamicState = &dynamic;
  info.layout = pipeline_layout_;
  info.renderPass = render_pass_;
  Check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                  &pipeline_),
        "Failed to create Vulkan graphics pipeline");

  vkDestroyShaderModule(device_, vert, nullptr);
  vkDestroyShaderModule(device_, frag, nullptr);
}

void VulkanSectionCache::CreateHudPipeline() {
  VkShaderModule vert = LoadShader("shaders/hud.vert.spv");
  VkShaderModule frag = LoadShader("shaders/hud.frag.spv");

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vert;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = frag;
  stages[1].pName = "main";

  VkVertexInputBindingDescription binding{};
  binding.binding = 0;
  binding.stride = sizeof(float) * 6;
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription attributes[2]{};
  attributes[0].location = 0;
  attributes[0].binding = 0;
  attributes[0].format = VK_FORMAT_R32G32_SFLOAT;
  attributes[0].offset = 0;
  attributes[1].location = 1;
  attributes[1].binding = 0;
  attributes[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
  attributes[1].offset = sizeof(float) * 2;

  VkPipelineVertexInputStateCreateInfo vertex_input{};
  vertex_input.sType =
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input.vertexBindingDescriptionCount = 1;
  vertex_input.pVertexBindingDescriptions = &binding;
  vertex_input.vertexAttributeDescriptionCount = 2;
  vertex_input.pVertexAttributeDescriptions = attributes;

  VkPipelineInputAssemblyStateCreateInfo assembly{};
  assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo viewport{};
  viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo raster{};
  raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo multisample{};
  multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineDepthStencilStateCreateInfo depth{};
  depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
  depth.depthTestEnable = VK_FALSE;
  depth.depthWriteEnable = VK_FALSE;

  VkPipelineColorBlendAttachmentState blend_attachment{};
  blend_attachment.blendEnable = VK_TRUE;
  blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
  blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
  blend_attachment.colorWriteMask =
      VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blend{};
  blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  blend.attachmentCount = 1;
  blend.pAttachments = &blend_attachment;

  const VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                     VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic{};
  dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamics;

  VkPipelineLayoutCreateInfo layout{};
  layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  Check(vkCreatePipelineLayout(device_, &layout, nullptr, &hud_layout_),
        "Failed to create Vulkan HUD pipeline layout");

  VkGraphicsPipelineCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  info.stageCount = 2;
  info.pStages = stages;
  info.pVertexInputState = &vertex_input;
  info.pInputAssemblyState = &assembly;
  info.pViewportState = &viewport;
  info.pRasterizationState = &raster;
  info.pMultisampleState = &multisample;
  info.pDepthStencilState = &depth;
  info.pColorBlendState = &blend;
  info.pDynamicState = &dynamic;
  info.layout = hud_layout_;
  info.renderPass = render_pass_;
  Check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                  &hud_pipeline_),
        "Failed to create Vulkan HUD pipeline");

  vkDestroyShaderModule(device_, vert, nullptr);
  vkDestroyShaderModule(device_, frag, nullptr);
}

void VulkanSectionCache::CreateCommands() {
  VkCommandPoolCreateInfo pool{};
  pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = graphics_family_;
  Check(vkCreateCommandPool(device_, &pool, nullptr, &command_pool_),
        "Failed to create Vulkan command pool");

  VkCommandBufferAllocateInfo alloc{};
  alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc.commandPool = command_pool_;
  alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc.commandBufferCount = 1;
  Check(vkAllocateCommandBuffers(device_, &alloc, &command_buffer_),
        "Failed to allocate Vulkan command buffer");
}

void VulkanSectionCache::CreateSync() {
  VkSemaphoreCreateInfo semaphore{};
  semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  Check(vkCreateSemaphore(device_, &semaphore, nullptr, &image_available_),
        "Failed to create Vulkan semaphore");
  Check(vkCreateSemaphore(device_, &semaphore, nullptr, &render_finished_),
        "Failed to create Vulkan semaphore");

  VkFenceCreateInfo fence{};
  fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  Check(vkCreateFence(device_, &fence, nullptr, &in_flight_),
        "Failed to create Vulkan fence");
}

void VulkanSectionCache::DestroySwapchain() {
  for (VkFramebuffer framebuffer : framebuffers_) {
    vkDestroyFramebuffer(device_, framebuffer, nullptr);
  }
  framebuffers_.clear();
  if (depth_view_ != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, depth_view_, nullptr);
    depth_view_ = VK_NULL_HANDLE;
  }
  if (depth_image_ != VK_NULL_HANDLE) {
    vkDestroyImage(device_, depth_image_, nullptr);
    depth_image_ = VK_NULL_HANDLE;
  }
  if (depth_memory_ != VK_NULL_HANDLE) {
    vkFreeMemory(device_, depth_memory_, nullptr);
    depth_memory_ = VK_NULL_HANDLE;
  }
  for (VkImageView view : swapchain_views_) {
    vkDestroyImageView(device_, view, nullptr);
  }
  swapchain_views_.clear();
  swapchain_images_.clear();
  if (swapchain_ != VK_NULL_HANDLE) {
    vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
  }
}

void VulkanSectionCache::DestroyBuffer(Buffer& buffer) {
  if (buffer.handle != VK_NULL_HANDLE) {
    vkDestroyBuffer(device_, buffer.handle, nullptr);
  }
  if (buffer.memory != VK_NULL_HANDLE) {
    vkFreeMemory(device_, buffer.memory, nullptr);
  }
  buffer = {};
}

void VulkanSectionCache::RetireBuffer(Buffer& buffer) {
  if (buffer.handle == VK_NULL_HANDLE && buffer.memory == VK_NULL_HANDLE) {
    buffer = {};
    return;
  }
  pending_destroy_after_fence_.push_back(buffer);
  buffer = {};
}

void VulkanSectionCache::FlushRetiredBuffers() {
  for (Buffer& buffer : pending_destroy_after_fence_) {
    DestroyBuffer(buffer);
  }
  pending_destroy_after_fence_.clear();
}

void VulkanSectionCache::WriteBuffer(Buffer& buffer, VkDeviceSize size,
                                     VkBufferUsageFlags usage,
                                     const void* data) {
  if (buffer.handle != VK_NULL_HANDLE && buffer.capacity >= size) {
    void* mapped = nullptr;
    Check(vkMapMemory(device_, buffer.memory, 0, size, 0, &mapped),
          "Failed to map Vulkan buffer memory");
    std::memcpy(mapped, data, static_cast<std::size_t>(size));
    vkUnmapMemory(device_, buffer.memory);
    return;
  }
  Buffer next = CreateBuffer(size, usage, data);
  RetireBuffer(buffer);
  buffer = next;
}

VulkanSectionCache::Buffer VulkanSectionCache::CreateBuffer(
    VkDeviceSize size, VkBufferUsageFlags usage, const void* data) {
  Buffer buffer;
  VkBufferCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  info.size = size;
  info.usage = usage;
  info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  Check(vkCreateBuffer(device_, &info, nullptr, &buffer.handle),
        "Failed to create Vulkan buffer");

  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, buffer.handle, &requirements);
  VkMemoryAllocateInfo alloc{};
  alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc.allocationSize = requirements.size;
  alloc.memoryTypeIndex = FindMemoryType(
      requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                       VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  Check(vkAllocateMemory(device_, &alloc, nullptr, &buffer.memory),
        "Failed to allocate Vulkan buffer memory");
  Check(vkBindBufferMemory(device_, buffer.handle, buffer.memory, 0),
        "Failed to bind Vulkan buffer memory");

  void* mapped = nullptr;
  Check(vkMapMemory(device_, buffer.memory, 0, size, 0, &mapped),
        "Failed to map Vulkan buffer memory");
  std::memcpy(mapped, data, static_cast<std::size_t>(size));
  vkUnmapMemory(device_, buffer.memory);
  buffer.capacity = size;
  return buffer;
}

std::uint32_t VulkanSectionCache::FindMemoryType(
    std::uint32_t type_bits, VkMemoryPropertyFlags properties) const {
  VkPhysicalDeviceMemoryProperties memory{};
  vkGetPhysicalDeviceMemoryProperties(physical_device_, &memory);
  for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
    if ((type_bits & (1u << i)) &&
        (memory.memoryTypes[i].propertyFlags & properties) == properties) {
      return i;
    }
  }
  throw std::runtime_error("Failed to find Vulkan memory type");
}

VkShaderModule VulkanSectionCache::LoadShader(
    const std::filesystem::path& relative) const {
  const std::vector<char> bytes = ReadBinary(resources_->Root() / relative);
  if (bytes.size() % 4 != 0) {
    throw std::runtime_error("SPIR-V size is not aligned: " +
                             relative.string());
  }
  std::vector<std::uint32_t> code(bytes.size() / 4);
  std::memcpy(code.data(), bytes.data(), bytes.size());

  VkShaderModuleCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  info.codeSize = bytes.size();
  info.pCode = code.data();
  VkShaderModule module = VK_NULL_HANDLE;
  Check(vkCreateShaderModule(device_, &info, nullptr, &module),
        "Failed to create Vulkan shader module");
  return module;
}

VkFormat VulkanSectionCache::FindDepthFormat() const {
  const VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT,
                                 VK_FORMAT_D32_SFLOAT_S8_UINT,
                                 VK_FORMAT_D24_UNORM_S8_UINT};
  for (VkFormat format : candidates) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device_, format, &properties);
    if (properties.optimalTilingFeatures &
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
      return format;
    }
  }
  throw std::runtime_error("No supported Vulkan depth format found");
}

}  // namespace glfw_learn::adapters
