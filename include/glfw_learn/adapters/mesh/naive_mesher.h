#pragma once

#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

class NaiveMesher final : public application::IMesher {
 public:
  application::SectionMesh Build(
      application::SectionId id,
      const std::vector<domain::Voxel>& snapshot) const override;
  application::SectionMesh Build(
      application::SectionId id, const std::vector<domain::Voxel>& snapshot,
      const std::vector<domain::LightCell>& lights) const override;
};

}  // namespace glfw_learn::adapters
