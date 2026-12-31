#pragma once

#include "glfw_learn/application/ports.h"
#include "glfw_learn/domain/types.h"

namespace glfw_learn::adapters {

inline constexpr int kSectionSize =
    domain::CellsFromMetersRounded(domain::kSectionMeters);

class SectionIndex final : public application::ISectionIndex {
 public:
  std::vector<application::SectionId> DirtySections(
      const std::vector<domain::WorldChange>& changes) const override;
  domain::Aabb SnapshotBounds(application::SectionId id) const override;
  application::SectionId SectionOf(domain::Vec3i point) const override;
};

application::SectionId SectionOf(domain::Vec3i point);
domain::Aabb SectionBounds(application::SectionId id);

}  // namespace glfw_learn::adapters
