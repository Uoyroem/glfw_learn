#pragma once

#include <unordered_map>

#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/application/ports.h"

struct GLFWwindow;

namespace glfw_learn::adapters {

class GlSectionCache final : public application::IGpuCache,
                             public application::IRenderer {
 public:
  GlSectionCache(GLFWwindow* window, const ResourceLoader& resources);
  ~GlSectionCache() override;

  GlSectionCache(const GlSectionCache&) = delete;
  GlSectionCache& operator=(const GlSectionCache&) = delete;

  void Upload(application::SectionId id,
              const application::SectionMesh& mesh) override;
  bool BeginFrame() override;
  void Draw(const application::Mat4& view_projection) override;
  void DrawOverlay(const std::vector<application::HudRect>& rects) override;
  void EndFrame() override;

 private:
  struct GpuSection {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    int index_count = 0;
    bool attribs_ready = false;
  };

  struct SectionIdHash {
    std::size_t operator()(const application::SectionId& id) const {
      return (static_cast<std::size_t>(id.x) * 73856093u) ^
             (static_cast<std::size_t>(id.y) * 19349663u) ^
             (static_cast<std::size_t>(id.z) * 83492791u);
    }
  };

  void Destroy(GpuSection& section);

  GLFWwindow* window_ = nullptr;
  unsigned int program_ = 0;
  unsigned int hud_program_ = 0;
  unsigned int hud_vao_ = 0;
  unsigned int hud_vbo_ = 0;
  std::unordered_map<application::SectionId, GpuSection, SectionIdHash>
      sections_;
};

}  // namespace glfw_learn::adapters
