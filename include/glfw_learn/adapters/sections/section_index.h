#pragma once

#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

inline constexpr int kSectionSize = 65536;

class SectionIndex final : public application::ISectionIndex {
 public:
  std::vector<application::SectionId> DirtySections(
      const std::vector<domain::WorldChange>& changes) const override;
  domain::Aabb SnapshotBounds(application::SectionId id) const override;
};

application::SectionId SectionOf(domain::Vec3i point);
domain::Aabb SectionBounds(application::SectionId id);

}  // namespace glfw_learn::adapters
