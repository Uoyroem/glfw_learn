#pragma once

#include <entt/entity/registry.hpp>
#include <unordered_map>

#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {

struct World::Impl {
  entt::registry registry;
  std::unordered_map<VoxelId, entt::entity> entities;
};

struct VoxelBody {
  VoxelId voxel = 0;
};

struct Static {};

struct Splittable {};

struct Density {
  double value = kPlainDensity;
};

struct Mass {
  double value = 1.0;
};

struct Velocity {
  double x = 0;
  double y = 0;
  double z = 0;
};

struct Friction {
  double value = kPlainFriction;
};

struct StepRemainder {
  double x = 0;
  double y = 0;
  double z = 0;
};

}  // namespace glfw_learn::domain
