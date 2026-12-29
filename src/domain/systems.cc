#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

#include "domain/world_impl.h"
#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {
namespace {

enum class Axis { Y = 0, X = 1, Z = 2 };

double& AxisValue(Velocity& velocity, Axis axis) {
  switch (axis) {
    case Axis::Y:
      return velocity.y;
    case Axis::X:
      return velocity.x;
    case Axis::Z:
      return velocity.z;
  }
  return velocity.y;
}

double& AxisValue(StepRemainder& remainder, Axis axis) {
  switch (axis) {
    case Axis::Y:
      return remainder.y;
    case Axis::X:
      return remainder.x;
    case Axis::Z:
      return remainder.z;
  }
  return remainder.y;
}

Vec3i AxisDelta(Axis axis, int sign) {
  switch (axis) {
    case Axis::Y:
      return Vec3i{0, sign * kGridStep, 0};
    case Axis::X:
      return Vec3i{sign * kGridStep, 0, 0};
    case Axis::Z:
      return Vec3i{0, 0, sign * kGridStep};
  }
  return Vec3i{0, sign * kGridStep, 0};
}

int PushStepCap(int extent) {
  return std::max(1, std::min(kMaxPushStepsPerFrame, extent / 16));
}

}  // namespace

int World::StepPhysics(double dt, PushIntent push) {
  if (dt <= 0.0) {
    return 0;
  }

  auto entity_of = [this](VoxelId id) -> entt::entity {
    const auto found = impl_->entities.find(id);
    return found == impl_->entities.end() ? entt::null : found->second;
  };

  if (push.active && IsGridStep(push.delta) && Find(push.id) != nullptr &&
      !IsStatic(push.id)) {
    const entt::entity entity = entity_of(push.id);
    if (entity != entt::null &&
        impl_->registry.all_of<Velocity, Density>(entity)) {
      const double density =
          std::max(impl_->registry.get<Density>(entity).value, 1.0e-9);
      const double accel = kPushAccel / density;
      Velocity& velocity = impl_->registry.get<Velocity>(entity);
      if (push.delta.x != 0) {
        velocity.x += (push.delta.x > 0 ? accel : -accel) * dt;
      } else if (push.delta.y != 0) {
        velocity.y += (push.delta.y > 0 ? accel : -accel) * dt;
      } else if (push.delta.z != 0) {
        velocity.z += (push.delta.z > 0 ? accel : -accel) * dt;
      }
    }
  }

  std::vector<VoxelId> dynamic_ids;
  dynamic_ids.reserve(voxels_.size());
  for (const auto& [id, _] : voxels_) {
    if (!IsStatic(id)) {
      dynamic_ids.push_back(id);
    }
  }
  std::sort(dynamic_ids.begin(), dynamic_ids.end());

  for (const VoxelId id : dynamic_ids) {
    const entt::entity entity = entity_of(id);
    if (entity == entt::null || !impl_->registry.all_of<Velocity>(entity)) {
      continue;
    }
    impl_->registry.get<Velocity>(entity).y -= kGravity * dt;
  }

  auto support_friction = [this](const Voxel& voxel) -> double {
    double friction = 0.0;
    bool supported = voxel.Bounds().min.y == 0;
    if (supported) {
      friction = kGroundFriction;
    }
    Aabb layer = voxel.Bounds();
    layer.max.y = layer.min.y;
    layer.min.y -= kGridStep;
    if (layer.min.y < layer.max.y) {
      std::vector<VoxelId> candidates;
      CollectOverlapping(layer, candidates);
      for (const VoxelId other_id : candidates) {
        if (other_id == voxel.id) {
          continue;
        }
        const Voxel& other = voxels_.at(other_id);
        if (!Overlaps(layer, other.Bounds())) {
          continue;
        }
        supported = true;
        const auto entity = impl_->entities.find(other_id);
        if (entity != impl_->entities.end()) {
          if (const Friction* other_friction =
                  impl_->registry.try_get<Friction>(entity->second)) {
            friction = std::max(friction, other_friction->value);
          }
        }
      }
    }
    return supported ? friction : -1.0;
  };

  for (const VoxelId id : dynamic_ids) {
    const Voxel* voxel = Find(id);
    const entt::entity entity = entity_of(id);
    if (voxel == nullptr || entity == entt::null ||
        !impl_->registry.all_of<Velocity, Friction, StepRemainder>(entity)) {
      continue;
    }
    const double support = support_friction(*voxel);
    Velocity& velocity = impl_->registry.get<Velocity>(entity);
    if (support >= 0.0) {
      const double damp = std::max(
          0.0,
          1.0 - (impl_->registry.get<Friction>(entity).value + support) * dt);
      velocity.x *= damp;
      velocity.z *= damp;
    }
  }

  for (const VoxelId id : dynamic_ids) {
    const Voxel* voxel = Find(id);
    const entt::entity entity = entity_of(id);
    if (voxel == nullptr || entity == entt::null ||
        !impl_->registry.all_of<Velocity>(entity)) {
      continue;
    }
    Velocity& velocity = impl_->registry.get<Velocity>(entity);
    const int extent = std::max(1, voxel->Extent());
    const double max_horiz = static_cast<double>(PushStepCap(extent)) / dt;
    const double max_up = max_horiz;
    const double max_down = static_cast<double>(kMaxFallStepsPerFrame) / dt;
    velocity.x = std::clamp(velocity.x, -max_horiz, max_horiz);
    velocity.z = std::clamp(velocity.z, -max_horiz, max_horiz);
    velocity.y = std::clamp(velocity.y, -max_down, max_up);
  }

  int moved = 0;
  const Axis axes[] = {Axis::Y, Axis::X, Axis::Z};
  for (const Axis axis : axes) {
    std::vector<VoxelId> order = dynamic_ids;
    if (axis == Axis::Y) {
      std::sort(order.begin(), order.end(), [this](VoxelId a, VoxelId b) {
        const Voxel* va = Find(a);
        const Voxel* vb = Find(b);
        if (va == nullptr || vb == nullptr) {
          return a < b;
        }
        if (va->origin.y != vb->origin.y) {
          return va->origin.y < vb->origin.y;
        }
        return a < b;
      });
    }
    std::unordered_set<VoxelId> carried;
    for (const VoxelId id : order) {
      if (carried.count(id) != 0 || Find(id) == nullptr) {
        continue;
      }
      const entt::entity entity = entity_of(id);
      if (entity == entt::null ||
          !impl_->registry.all_of<Velocity, StepRemainder>(entity)) {
        continue;
      }

      Velocity& velocity = impl_->registry.get<Velocity>(entity);
      StepRemainder& remainder = impl_->registry.get<StepRemainder>(entity);
      double& axis_velocity = AxisValue(velocity, axis);
      double& axis_remainder = AxisValue(remainder, axis);
      if (axis == Axis::Y && axis_velocity <= 0.0) {
        const Voxel* current = Find(id);
        if (current != nullptr && support_friction(*current) >= 0.0) {
          axis_velocity = 0.0;
          axis_remainder = 0.0;
          continue;
        }
      }
      axis_remainder += axis_velocity * dt;

      const Voxel* voxel = Find(id);
      const int extent = voxel != nullptr ? std::max(1, voxel->Extent()) : 1;
      const int step_cap = axis == Axis::Y && axis_velocity < 0.0
                               ? kMaxFallStepsPerFrame
                               : PushStepCap(extent);
      int steps = 0;
      while (std::fabs(axis_remainder) >= 1.0 && steps < step_cap) {
        const int sign = axis_remainder > 0.0 ? 1 : -1;
        std::vector<VoxelId> chain;
        if (!PushChain(id, AxisDelta(axis, sign), chain)) {
          axis_velocity = 0.0;
          axis_remainder = 0.0;
          break;
        }
        axis_remainder -= static_cast<double>(sign);
        ++steps;
        ++moved;
        for (const VoxelId member : chain) {
          carried.insert(member);
          if (member == id) {
            continue;
          }
          const entt::entity other = entity_of(member);
          if (other == entt::null ||
              !impl_->registry.all_of<Velocity, StepRemainder>(other)) {
            continue;
          }
          AxisValue(impl_->registry.get<Velocity>(other), axis) = axis_velocity;
          AxisValue(impl_->registry.get<StepRemainder>(other), axis) = 0.0;
        }
      }
    }
  }

  return moved;
}

}  // namespace glfw_learn::domain
