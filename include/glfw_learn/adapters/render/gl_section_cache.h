#pragma once

#include <unordered_map>

#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

class GlSectionCache final : public application::IGpuCache,
                             public application::IRenderer {
 public:
  explicit GlSectionCache(const ResourceLoader& resources);
  ~GlSectionCache() override;

  GlSectionCache(const GlSectionCache&) = delete;
  GlSectionCache& operator=(const GlSectionCache&) = delete;

  void Upload(application::SectionId id,
              const application::SectionMesh& mesh) override;
  void Draw(const application::Mat4& view_projection) override;

 private:
  struct GpuSection {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    int index_count = 0;
  };

  struct SectionIdHash {
    std::size_t operator()(const application::SectionId& id) const {
      return (static_cast<std::size_t>(id.x) * 73856093u) ^
             (static_cast<std::size_t>(id.y) * 19349663u) ^
             (static_cast<std::size_t>(id.z) * 83492791u);
    }
  };

  void Destroy(GpuSection& section);

  unsigned int program_ = 0;
  std::unordered_map<application::SectionId, GpuSection, SectionIdHash> sections_;
};

}  // namespace glfw_learn::adapters
