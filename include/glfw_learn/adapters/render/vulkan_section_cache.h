#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/adapters/render/vulkan_surface.h"
#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

class VulkanSectionCache final : public application::IGpuCache,
                                 public application::IRenderer {
 public:
  VulkanSectionCache(const IVulkanSurface& surface,
                     const ResourceLoader& resources);
  ~VulkanSectionCache() override;

  VulkanSectionCache(const VulkanSectionCache&) = delete;
  VulkanSectionCache& operator=(const VulkanSectionCache&) = delete;

  void Upload(application::SectionId id,
              const application::SectionMesh& mesh) override;
  bool BeginFrame() override;
  void Draw(const application::Mat4& view_projection) override;
  void DrawOverlay(const std::vector<application::HudRect>& rects) override;
  void EndFrame() override;

 private:
  struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize capacity = 0;
  };

  struct GpuSection {
    Buffer vertices;
    Buffer indices;
    std::uint32_t index_count = 0;
  };

  struct SectionIdHash {
    std::size_t operator()(const application::SectionId& id) const {
      return (static_cast<std::size_t>(id.x) * 73856093u) ^
             (static_cast<std::size_t>(id.y) * 19349663u) ^
             (static_cast<std::size_t>(id.z) * 83492791u);
    }
  };

  void CreateInstance();
  void CreateSurface();
  void PickPhysicalDevice();
  void CreateDevice();
  bool CreateSwapchain();
  bool RecreateSwapchain();
  void NoteSurfaceResult(VkResult result);
  void CreateRenderPass();
  void CreateDepthResources();
  void CreateFramebuffers();
  void CreatePipeline();
  void CreateHudPipeline();
  void CreateCommands();
  void CreateSync();
  void DestroySwapchain();
  void DestroyBuffer(Buffer& buffer);
  void RetireBuffer(Buffer& buffer);
  void FlushRetiredBuffers();
  void WriteBuffer(Buffer& buffer, VkDeviceSize size, VkBufferUsageFlags usage,
                   const void* data);
  Buffer CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      const void* data);
  std::uint32_t FindMemoryType(std::uint32_t type_bits,
                               VkMemoryPropertyFlags properties) const;
  VkShaderModule LoadShader(const std::filesystem::path& relative) const;
  VkFormat FindDepthFormat() const;

  const IVulkanSurface* window_surface_ = nullptr;
  const ResourceLoader* resources_ = nullptr;

  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue graphics_queue_ = VK_NULL_HANDLE;
  VkQueue present_queue_ = VK_NULL_HANDLE;
  std::uint32_t graphics_family_ = 0;
  std::uint32_t present_family_ = 0;

  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat swapchain_format_ = VK_FORMAT_B8G8R8A8_UNORM;
  VkExtent2D swapchain_extent_{};
  std::vector<VkImage> swapchain_images_;
  std::vector<VkImageView> swapchain_views_;
  std::vector<VkFramebuffer> framebuffers_;

  VkImage depth_image_ = VK_NULL_HANDLE;
  VkDeviceMemory depth_memory_ = VK_NULL_HANDLE;
  VkImageView depth_view_ = VK_NULL_HANDLE;
  VkFormat depth_format_ = VK_FORMAT_D32_SFLOAT;

  VkRenderPass render_pass_ = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkPipelineLayout hud_layout_ = VK_NULL_HANDLE;
  VkPipeline hud_pipeline_ = VK_NULL_HANDLE;
  Buffer overlay_vertices_;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
  VkSemaphore image_available_ = VK_NULL_HANDLE;
  VkSemaphore render_finished_ = VK_NULL_HANDLE;
  VkFence in_flight_ = VK_NULL_HANDLE;

  std::uint32_t image_index_ = 0;
  bool maintenance1_ = false;
  bool swapchain_dirty_ = false;
  bool frame_open_ = false;
  bool suboptimal_ignored_ = false;
  std::unordered_map<application::SectionId, GpuSection, SectionIdHash>
      sections_;
  std::vector<Buffer> pending_destroy_after_fence_;
};

}  // namespace glfw_learn::adapters
