#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "domain/world_impl.h"
#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {
namespace {

// Equal speeds count as contact. This only hides float rounding, in cells/s.
constexpr double kContactSpeedSlop = 1.0e-6;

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

double AxisValue(const Velocity& velocity, Axis axis) {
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

double AxisValue(const StepRemainder& remainder, Axis axis) {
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

int StepBudget(double velocity, double dt) {
  const int needed = static_cast<int>(std::ceil(std::fabs(velocity) * dt)) + 1;
  const int safety = static_cast<int>(std::ceil(kMaxSpeed * dt)) + 2;
  return std::max(1, std::min(needed, safety));
}

double HorizLength(double x, double z) { return std::sqrt(x * x + z * z); }

void Approach(double& value, double target, double max_delta) {
  const double delta = target - value;
  if (std::fabs(delta) <= max_delta) {
    value = target;
    return;
  }
  value += delta > 0.0 ? max_delta : -max_delta;
}

bool FacesTouch(const Voxel& a, const Voxel& b, int axis) {
  const Aabb aa = a.Bounds();
  const Aabb bb = b.Bounds();
  const bool y_overlap = aa.min.y < bb.max.y && aa.max.y > bb.min.y;
  if (!y_overlap) {
    return false;
  }
  if (axis == 0) {
    const bool z_overlap = aa.min.z < bb.max.z && aa.max.z > bb.min.z;
    return z_overlap && (aa.max.x == bb.min.x || bb.max.x == aa.min.x);
  }
  const bool x_overlap = aa.min.x < bb.max.x && aa.max.x > bb.min.x;
  return x_overlap && (aa.max.z == bb.min.z || bb.max.z == aa.min.z);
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

  auto friction_of = [this, &entity_of](VoxelId id) -> Friction {
    const entt::entity entity = entity_of(id);
    if (entity != entt::null) {
      if (const Friction* friction =
              impl_->registry.try_get<Friction>(entity)) {
        return *friction;
      }
    }
    return Friction{kGroundFriction, kGroundKineticFriction};
  };

  auto mass_of = [this, &entity_of](VoxelId id) -> double {
    const entt::entity entity = entity_of(id);
    if (entity != entt::null) {
      if (const Mass* mass = impl_->registry.try_get<Mass>(entity)) {
        return std::max(mass->value, 1.0e-9);
      }
    }
    return 1.0;
  };

  double dir_x = push.dir_x;
  double dir_y = push.dir_y;
  double dir_z = push.dir_z;
  if (push.active && HorizLength(dir_x, dir_z) < 1.0e-9 &&
      std::fabs(dir_y) < 1.0e-9 && IsGridStep(push.delta)) {
    dir_x = static_cast<double>(push.delta.x);
    dir_y = static_cast<double>(push.delta.y);
    dir_z = static_cast<double>(push.delta.z);
  }
  const double horiz = HorizLength(dir_x, dir_z);
  if (horiz > 1.0e-9) {
    dir_x /= horiz;
    dir_z /= horiz;
  }

  if (push.active && Find(push.id) != nullptr && !IsStatic(push.id) &&
      (horiz > 1.0e-9 || std::fabs(dir_y) > 1.0e-9)) {
    const entt::entity entity = entity_of(push.id);
    if (entity != entt::null && impl_->registry.all_of<Velocity>(entity)) {
      Velocity& velocity = impl_->registry.get<Velocity>(entity);
      if (push.sharp) {
        const double impulse = kSharpPushAccel * kSharpPushSeconds;
        velocity.x += dir_x * impulse;
        velocity.z += dir_z * impulse;
        velocity.y += (dir_y > 0.0 ? 1.0 : dir_y < 0.0 ? -1.0 : 0.0) * impulse;
      } else {
        velocity.x += dir_x * kPushAccel * dt;
        velocity.z += dir_z * kPushAccel * dt;
        velocity.y += (dir_y > 0.0   ? 1.0
                       : dir_y < 0.0 ? -1.0
                                     : 0.0) *
                      kLiftAccel * dt;
      }
    }
  }

  auto find_support = [this](const Voxel& voxel) -> VoxelId {
    if (voxel.Bounds().min.y == 0) {
      return 0;
    }
    Aabb layer = voxel.Bounds();
    layer.max.y = layer.min.y;
    layer.min.y -= kGridStep;
    VoxelId best = 0;
    int best_overlap = 0;
    if (layer.min.y < layer.max.y) {
      std::vector<VoxelId> candidates;
      CollectOverlapping(layer, candidates);
      for (const VoxelId other_id : candidates) {
        if (other_id == voxel.id) {
          continue;
        }
        const Aabb other = voxels_.at(other_id).Bounds();
        if (!Overlaps(layer, other)) {
          continue;
        }
        const int overlap_x = std::min(layer.max.x, other.max.x) -
                              std::max(layer.min.x, other.min.x);
        const int overlap_z = std::min(layer.max.z, other.max.z) -
                              std::max(layer.min.z, other.min.z);
        const int overlap = std::max(0, overlap_x) * std::max(0, overlap_z);
        if (overlap > best_overlap ||
            (overlap == best_overlap && (best == 0 || other_id < best))) {
          best_overlap = overlap;
          best = other_id;
        }
      }
    }
    return best;
  };

  auto supported = [this](const Voxel& voxel) {
    Aabb layer = voxel.Bounds();
    layer.max.y = layer.min.y;
    layer.min.y -= kGridStep;
    return layer.max.y == 0 || OverlapsAny(layer, voxel.id);
  };

  std::unordered_set<VoxelId> driven;
  if (push.active && Find(push.id) != nullptr) {
    VoxelId current = push.id;
    while (current != 0 && driven.insert(current).second) {
      const Voxel* voxel = Find(current);
      if (voxel == nullptr) {
        break;
      }
      current = find_support(*voxel);
    }
  }

  auto touching_neighbors = [this](const Voxel& voxel, int axis, int sign) {
    std::vector<VoxelId> found;
    Aabb side = voxel.Bounds();
    if (axis == 0) {
      if (sign > 0) {
        side.min.x = side.max.x;
        side.max.x += kGridStep;
      } else {
        side.max.x = side.min.x;
        side.min.x -= kGridStep;
      }
    } else if (sign > 0) {
      side.min.z = side.max.z;
      side.max.z += kGridStep;
    } else {
      side.max.z = side.min.z;
      side.min.z -= kGridStep;
    }
    std::vector<VoxelId> candidates;
    CollectOverlapping(side, candidates);
    for (const VoxelId other_id : candidates) {
      if (other_id != voxel.id &&
          FacesTouch(voxel, voxels_.at(other_id), axis)) {
        found.push_back(other_id);
      }
    }
    return found;
  };

  auto remember_press = [this](VoxelId a, VoxelId b) {
    if (a == 0 || b == 0 || a == b) {
      return;
    }
    for (const SidePress& press : impl_->presses) {
      if ((press.a == a && press.b == b) || (press.a == b && press.b == a)) {
        return;
      }
    }
    impl_->presses.push_back(SidePress{a, b});
  };

  if (push.active && horiz > 1.0e-9 && Find(push.id) != nullptr) {
    const Voxel& pusher = *Find(push.id);
    if (std::fabs(dir_x) > 1.0e-6) {
      for (const VoxelId other :
           touching_neighbors(pusher, 0, dir_x >= 0.0 ? 1 : -1)) {
        remember_press(push.id, other);
      }
    }
    if (std::fabs(dir_z) > 1.0e-6) {
      for (const VoxelId other :
           touching_neighbors(pusher, 1, dir_z >= 0.0 ? 1 : -1)) {
        remember_press(push.id, other);
      }
    }
  }

  impl_->presses.erase(
      std::remove_if(impl_->presses.begin(), impl_->presses.end(),
                     [this](const SidePress& press) {
                       const Voxel* a = Find(press.a);
                       const Voxel* b = Find(press.b);
                       if (a == nullptr || b == nullptr) {
                         return true;
                       }
                       return !FacesTouch(*a, *b, 0) && !FacesTouch(*a, *b, 1);
                     }),
      impl_->presses.end());

  // Sleeping bodies may only be skipped while nothing around them can change
  // their state. An awake body can carry whatever rests on it and lift what it
  // is pressed to, so those join the step too, all the way up the stack.
  std::unordered_map<VoxelId, std::vector<VoxelId>> pressed;
  for (const SidePress& press : impl_->presses) {
    pressed[press.a].push_back(press.b);
    pressed[press.b].push_back(press.a);
  }
  std::vector<VoxelId> active;
  std::unordered_set<VoxelId> is_active;
  auto activate = [&](VoxelId id) {
    if (!IsStatic(id) && is_active.insert(id).second) {
      active.push_back(id);
    }
  };
  for (const VoxelId id : impl_->awake) {
    activate(id);
  }
  impl_->awake.clear();
  for (const VoxelId id : driven) {
    activate(id);
  }
  std::vector<VoxelId> riders;
  for (std::size_t i = 0; i < active.size(); ++i) {
    const VoxelId id = active[i];
    Aabb layer = voxels_.at(id).Bounds();
    layer.min.y = layer.max.y;
    layer.max.y += kGridStep;
    CollectOverlapping(layer, riders);
    for (const VoxelId rider : riders) {
      activate(rider);
    }
    if (const auto partners = pressed.find(id); partners != pressed.end()) {
      for (const VoxelId partner : partners->second) {
        activate(partner);
      }
    }
  }
  std::sort(active.begin(), active.end());

  std::vector<StepRemainder> start_remainders;
  start_remainders.reserve(active.size());
  for (const VoxelId id : active) {
    const entt::entity entity = entity_of(id);
    start_remainders.push_back(impl_->registry.get<StepRemainder>(entity));
    impl_->registry.get<Velocity>(entity).y -= kGravity * dt;
  }

  std::vector<VoxelId> by_height = active;
  std::sort(by_height.begin(), by_height.end(), [this](VoxelId a, VoxelId b) {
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

  // One 60 Hz calm increment is 0.05 m/s. Keep the stick window strictly
  // above that step, and leave a small slop so relative == stick_speed still
  // sticks after float rounding.
  const double stick_speed =
      std::max(CellsFromMeters(0.05), kPushAccel * dt) + CellsFromMeters(1.0e-4);

  auto support_sticks = [&](VoxelId rider_id, VoxelId support_id) -> bool {
    const entt::entity rider_entity = entity_of(rider_id);
    const entt::entity support_entity = entity_of(support_id);
    if (rider_entity == entt::null || support_entity == entt::null ||
        !impl_->registry.all_of<Velocity>(rider_entity) ||
        !impl_->registry.all_of<Velocity, PrevHoriz>(support_entity)) {
      return false;
    }
    const Velocity& rider_velocity =
        impl_->registry.get<Velocity>(rider_entity);
    const Velocity& support_velocity =
        impl_->registry.get<Velocity>(support_entity);
    const PrevHoriz& prev = impl_->registry.get<PrevHoriz>(support_entity);
    const double ax = (support_velocity.x - prev.x) / dt;
    const double az = (support_velocity.z - prev.z) / dt;
    const double support_accel = HorizLength(ax, az);
    const double mu_s =
        std::min(friction_of(rider_id).value, friction_of(support_id).value);
    const double relative = HorizLength(rider_velocity.x - support_velocity.x,
                                        rider_velocity.z - support_velocity.z);
    return support_accel <= mu_s * kGravity && relative <= stick_speed;
  };

  for (const VoxelId id : by_height) {
    const Voxel* voxel = Find(id);
    const entt::entity entity = entity_of(id);
    if (voxel == nullptr || entity == entt::null ||
        !impl_->registry.all_of<Velocity, Friction, StepRemainder>(entity)) {
      continue;
    }
    Velocity& velocity = impl_->registry.get<Velocity>(entity);
    StepRemainder& remainder = impl_->registry.get<StepRemainder>(entity);
    const VoxelId support_id = find_support(*voxel);
    const bool on_ground = voxel->Bounds().min.y == 0;
    if (!on_ground && support_id == 0) {
      continue;
    }

    if (support_id == 0 || IsStatic(support_id)) {
      if (driven.count(id) != 0) {
        continue;
      }
      const Friction self = friction_of(id);
      const Friction support_mu =
          support_id == 0 ? Friction{kGroundFriction, kGroundKineticFriction}
                          : friction_of(support_id);
      const double mu_k = std::min(self.kinetic, support_mu.kinetic);
      Approach(velocity.x, 0.0, mu_k * kGravity * dt);
      Approach(velocity.z, 0.0, mu_k * kGravity * dt);
      continue;
    }

    const entt::entity support_entity = entity_of(support_id);
    if (support_entity == entt::null ||
        !impl_->registry.all_of<Velocity, PrevHoriz, StepRemainder>(
            support_entity)) {
      continue;
    }
    const Velocity& support_velocity =
        impl_->registry.get<Velocity>(support_entity);
    const double mu_k =
        std::min(friction_of(id).kinetic, friction_of(support_id).kinetic);
    if (support_sticks(id, support_id)) {
      if (push.active && push.id == id && !IsStatic(support_id)) {
        Velocity& driven_support =
            impl_->registry.get<Velocity>(support_entity);
        driven_support.x = velocity.x;
        driven_support.z = velocity.z;
      }
      velocity.x = impl_->registry.get<Velocity>(support_entity).x;
      velocity.z = impl_->registry.get<Velocity>(support_entity).z;
      remainder.x = impl_->registry.get<StepRemainder>(support_entity).x;
      remainder.z = impl_->registry.get<StepRemainder>(support_entity).z;
    } else {
      const double max_delta = mu_k * kGravity * dt;
      Approach(velocity.x, support_velocity.x, max_delta);
      Approach(velocity.z, support_velocity.z, max_delta);
    }
  }

  if (push.active && !push.sharp && Find(push.id) != nullptr &&
      !IsStatic(push.id)) {
    VoxelId rider_id = push.id;
    std::unordered_set<VoxelId> carried_down;
    while (carried_down.insert(rider_id).second) {
      const Voxel* rider_voxel = Find(rider_id);
      if (rider_voxel == nullptr) {
        break;
      }
      const VoxelId support_id = find_support(*rider_voxel);
      if (support_id == 0 || IsStatic(support_id)) {
        break;
      }
      if (!support_sticks(rider_id, support_id)) {
        break;
      }
      const entt::entity rider_entity = entity_of(rider_id);
      const entt::entity support_entity = entity_of(support_id);
      if (rider_entity == entt::null || support_entity == entt::null ||
          !impl_->registry.all_of<Velocity, StepRemainder>(rider_entity) ||
          !impl_->registry.all_of<Velocity, StepRemainder>(support_entity)) {
        break;
      }
      const Velocity& rider_velocity =
          impl_->registry.get<Velocity>(rider_entity);
      Velocity& support_velocity =
          impl_->registry.get<Velocity>(support_entity);
      support_velocity.x = rider_velocity.x;
      support_velocity.z = rider_velocity.z;
      const StepRemainder& rider_remainder =
          impl_->registry.get<StepRemainder>(rider_entity);
      StepRemainder& support_remainder =
          impl_->registry.get<StepRemainder>(support_entity);
      support_remainder.x = rider_remainder.x;
      support_remainder.z = rider_remainder.z;
      rider_id = support_id;
    }
  }

  for (const VoxelId id : active) {
    const Voxel* voxel = Find(id);
    const entt::entity entity = entity_of(id);
    if (voxel == nullptr || entity == entt::null ||
        !impl_->registry.all_of<Velocity>(entity)) {
      continue;
    }
    double friction_force = 0.0;
    double carrier_vy = 0.0;
    int carriers = 0;
    std::vector<VoxelId> lifters;
    const auto partners = pressed.find(id);
    if (partners == pressed.end()) {
      continue;
    }
    for (const VoxelId other : partners->second) {
      const entt::entity other_entity = entity_of(other);
      if (other_entity == entt::null ||
          !impl_->registry.all_of<Velocity>(other_entity)) {
        continue;
      }
      const double mu =
          std::min(friction_of(id).value, friction_of(other).value);
      const Voxel* other_voxel = Find(other);
      const double clamp =
          other_voxel == nullptr
              ? CellsFromMeters(kPlainClampAccelMps2)
              : CellsFromMeters(ClampAccelMps2Of(other_voxel->type));
      friction_force += mu * mass_of(other) * clamp;
      const double other_vy = impl_->registry.get<Velocity>(other_entity).y;
      if (other_vy > 0.0) {
        carrier_vy += other_vy;
        ++carriers;
        lifters.push_back(other);
      }
    }
    if (lifters.empty()) {
      continue;
    }
    Velocity& velocity = impl_->registry.get<Velocity>(entity);
    const double weight = mass_of(id) * kGravity;
    if (friction_force >= weight) {
      velocity.y = carrier_vy / static_cast<double>(carriers);
      const double reaction =
          (friction_force / static_cast<double>(lifters.size())) /
          std::max(mass_of(lifters.front()), 1.0e-9);
      for (const VoxelId lifter : lifters) {
        const entt::entity lifter_entity = entity_of(lifter);
        if (lifter_entity != entt::null &&
            impl_->registry.all_of<Velocity>(lifter_entity) &&
            !IsStatic(lifter)) {
          impl_->registry.get<Velocity>(lifter_entity).y -=
              std::min(reaction * dt, std::max(0.0, velocity.y) * 0.25);
        }
      }
    } else {
      velocity.y += (friction_force / mass_of(id)) * dt;
    }
  }

  for (const VoxelId id : active) {
    const Voxel* voxel = Find(id);
    const entt::entity entity = entity_of(id);
    if (voxel == nullptr || entity == entt::null ||
        !impl_->registry.all_of<Velocity>(entity)) {
      continue;
    }
    Velocity& velocity = impl_->registry.get<Velocity>(entity);
    velocity.x = std::clamp(velocity.x, -kMaxSpeed, kMaxSpeed);
    velocity.z = std::clamp(velocity.z, -kMaxSpeed, kMaxSpeed);
    velocity.y = std::clamp(velocity.y, -kMaxSpeed, kMaxSpeed);
  }

  // Bodies that take part in an inelastic contact along one axis step. Starts
  // from the mover and absorbs the slowest touched body first, until every
  // body still in the way is already moving away from the group.
  auto contact_group = [&](VoxelId id, Axis axis, int sign) {
    const Vec3i delta = AxisDelta(axis, sign);
    auto speed_of = [&](VoxelId member) {
      const Velocity* velocity =
          impl_->registry.try_get<Velocity>(entity_of(member));
      return velocity == nullptr ? 0.0 : AxisValue(*velocity, axis) * sign;
    };
    std::set<std::pair<double, VoxelId>> waiting;
    std::unordered_set<VoxelId> seen{id};
    std::vector<VoxelId> group;
    std::vector<VoxelId> candidates;
    double mass_sum = 0.0;
    double momentum = 0.0;
    auto absorb = [&](VoxelId member) {
      group.push_back(member);
      mass_sum += mass_of(member);
      momentum += mass_of(member) * speed_of(member);
      const Aabb dest = Shift(voxels_.at(member).Bounds(), delta);
      CollectOverlapping(dest, candidates);
      for (const VoxelId other : candidates) {
        if (Overlaps(dest, voxels_.at(other).Bounds()) &&
            seen.insert(other).second) {
          waiting.emplace(speed_of(other), other);
        }
      }
    };
    absorb(id);
    while (!waiting.empty()) {
      const auto slowest = waiting.begin();
      if (slowest->first > momentum / mass_sum + kContactSpeedSlop) {
        break;
      }
      const VoxelId next = slowest->second;
      waiting.erase(slowest);
      absorb(next);
    }
    return group;
  };

  // A shove reached a sleeping body. Give it the state it would have had if it
  // had taken part from the start: until the vertical pass zeroes it, gravity
  // is already in its speed.
  std::vector<VoxelId> shoved_awake;
  auto wake_shoved = [&](VoxelId id, Axis axis) {
    if (!is_active.insert(id).second) {
      return;
    }
    shoved_awake.push_back(id);
    if (axis == Axis::Y) {
      impl_->registry.get<Velocity>(entity_of(id)).y -= kGravity * dt;
    }
  };

  int moved = 0;
  const Axis axes[] = {Axis::Y, Axis::X, Axis::Z};
  for (const Axis axis : axes) {
    std::vector<VoxelId> order = active;
    if (axis == Axis::Y) {
      order = by_height;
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
        if (current != nullptr && supported(*current)) {
          axis_velocity = 0.0;
          axis_remainder = 0.0;
          continue;
        }
      }
      axis_remainder += axis_velocity * dt;

      const int step_cap = StepBudget(axis_velocity, dt);
      int steps = 0;
      while (std::fabs(axis_remainder) >= 1.0 && steps < step_cap) {
        const int sign = axis_remainder > 0.0 ? 1 : -1;
        const Vec3i delta = AxisDelta(axis, sign);
        std::vector<VoxelId> chain;
        if (!GatherPushChain(id, delta, chain)) {
          axis_velocity = 0.0;
          axis_remainder = 0.0;
          break;
        }

        double shared_velocity = axis_velocity;
        double shared_remainder = axis_remainder;
        bool blocked_by_leaver = false;
        if (chain.size() > 1) {
          for (const VoxelId member : chain) {
            wake_shoved(member, axis);
          }
          const std::vector<VoxelId> contact = contact_group(id, axis, sign);
          blocked_by_leaver = contact.size() < chain.size();
          if (contact.size() == 1) {
            // Everything ahead is leaving. Keep speed and remainder, and take
            // the cell once it is free.
            break;
          }
          double mass_sum = 0.0;
          double momentum = 0.0;
          double remainder_sum = 0.0;
          for (const VoxelId member : contact) {
            const entt::entity member_entity = entity_of(member);
            if (member_entity == entt::null ||
                !impl_->registry.all_of<Velocity, StepRemainder>(
                    member_entity)) {
              continue;
            }
            const double mass = mass_of(member);
            mass_sum += mass;
            momentum +=
                mass * AxisValue(impl_->registry.get<Velocity>(member_entity),
                                 axis);
            remainder_sum +=
                mass *
                AxisValue(impl_->registry.get<StepRemainder>(member_entity),
                          axis);
          }
          if (mass_sum > 0.0) {
            shared_velocity = momentum / mass_sum;
            shared_remainder = remainder_sum / mass_sum;
          }
          for (const VoxelId member : contact) {
            carried.insert(member);
            const entt::entity member_entity = entity_of(member);
            if (member_entity == entt::null ||
                !impl_->registry.all_of<Velocity, StepRemainder>(
                    member_entity)) {
              continue;
            }
            AxisValue(impl_->registry.get<Velocity>(member_entity), axis) =
                shared_velocity;
            AxisValue(impl_->registry.get<StepRemainder>(member_entity), axis) =
                shared_remainder;
          }
          axis_velocity = shared_velocity;
          axis_remainder = shared_remainder;
          if (blocked_by_leaver || std::fabs(shared_remainder) < 1.0 ||
              shared_remainder * static_cast<double>(sign) <= 0.0) {
            break;
          }
        }

        if (!ShiftOccupancy(chain, delta)) {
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
          AxisValue(impl_->registry.get<StepRemainder>(other), axis) =
              axis_remainder;
        }
      }
    }
  }

  for (std::size_t i = 0; i < active.size(); ++i) {
    const entt::entity entity = entity_of(active[i]);
    const Velocity& velocity = impl_->registry.get<Velocity>(entity);
    const StepRemainder& remainder = impl_->registry.get<StepRemainder>(entity);
    const StepRemainder& start = start_remainders[i];
    PrevHoriz& prev = impl_->registry.get<PrevHoriz>(entity);
    // The step changed nothing, so the next one will not either. A whole cell
    // in the remainder means the body still waits for a free cell.
    const bool rests = velocity.x == 0.0 && velocity.y == 0.0 &&
                       velocity.z == 0.0 && prev.x == 0.0 && prev.z == 0.0 &&
                       remainder.x == start.x && remainder.y == start.y &&
                       remainder.z == start.z &&
                       std::fabs(remainder.x) < 1.0 &&
                       std::fabs(remainder.y) < 1.0 &&
                       std::fabs(remainder.z) < 1.0;
    prev.x = velocity.x;
    prev.z = velocity.z;
    if (!rests) {
      WakeBody(active[i]);
    }
  }
  for (const VoxelId id : shoved_awake) {
    const entt::entity entity = entity_of(id);
    const Velocity& velocity = impl_->registry.get<Velocity>(entity);
    PrevHoriz& prev = impl_->registry.get<PrevHoriz>(entity);
    prev.x = velocity.x;
    prev.z = velocity.z;
    WakeBody(id);
  }

  return moved;
}

}  // namespace glfw_learn::domain
