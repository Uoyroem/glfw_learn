#pragma once

#include <entt/entity/registry.hpp>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {

struct SidePress {
  VoxelId a = 0;
  VoxelId b = 0;
};

struct World::Impl {
  entt::registry registry;
  std::unordered_map<VoxelId, entt::entity> entities;
  std::vector<SidePress> presses;
  // Dynamic bodies the next step must integrate. Everything else rests: a step
  // would leave its state as it is.
  std::unordered_set<VoxelId> awake;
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
  double kinetic = kPlainKineticFriction;
};

struct PrevHoriz {
  double x = 0;
  double z = 0;
};

struct StepRemainder {
  double x = 0;
  double y = 0;
  double z = 0;
};

}  // namespace glfw_learn::domain
