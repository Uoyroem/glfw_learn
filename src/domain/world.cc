#include "glfw_learn/domain/world.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <unordered_set>

#include "domain/world_impl.h"

namespace glfw_learn::domain {
namespace {

bool SameFace(FaceProps a, FaceProps b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a &&
         a.light == b.light;
}

bool FaceOnParentBoundary(const Voxel& child, const Voxel& parent,
                          FaceDir face) {
  const int extent = child.Extent();
  switch (face) {
    case FaceDir::Front:
      return child.origin.z + extent == parent.origin.z + parent.Extent();
    case FaceDir::Back:
      return child.origin.z == parent.origin.z;
    case FaceDir::Top:
      return child.origin.y + extent == parent.origin.y + parent.Extent();
    case FaceDir::Bottom:
      return child.origin.y == parent.origin.y;
    case FaceDir::Right:
      return child.origin.x + extent == parent.origin.x + parent.Extent();
    case FaceDir::Left:
      return child.origin.x == parent.origin.x;
  }
  return false;
}

int FloorDiv(int value, int divisor) {
  if (value >= 0) {
    return value / divisor;
  }
  return -(((-value) + divisor - 1) / divisor);
}

std::uint64_t CellKey(int x, int y, int z) {
  const auto pack = [](int value) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                      0x1fffffu);
  };
  return pack(x) | (pack(y) << 21) | (pack(z) << 42);
}

std::array<Vec3i, 8> OctetOrigins(Vec3i parent_origin, int child_extent) {
  std::array<Vec3i, 8> origins{};
  int index = 0;
  for (int dy = 0; dy < 2; ++dy) {
    for (int dz = 0; dz < 2; ++dz) {
      for (int dx = 0; dx < 2; ++dx) {
        origins[static_cast<std::size_t>(index)] =
            Vec3i{parent_origin.x + dx * child_extent,
                  parent_origin.y + dy * child_extent,
                  parent_origin.z + dz * child_extent};
        ++index;
      }
    }
  }
  return origins;
}

}  // namespace

World::World() : impl_(std::make_unique<Impl>()) {}

World::~World() = default;

std::optional<VoxelId> World::AddVoxel(Vec3i origin, int level, FaceProps fill,
                                       VoxelTypeId type, Emissive emissive) {
  const int size = SizeCodeFromLevel(level);
  const int extent = VoxelExtent(size);
  if (extent <= 0 || !IsAligned(origin, extent) || !IsKnownVoxelType(type)) {
    return std::nullopt;
  }
  if (emissive.level > kMaxLightLevel) {
    emissive.level = kMaxLightLevel;
  }

  Voxel voxel;
  voxel.id = next_id_;
  voxel.origin = origin;
  voxel.size = size;
  voxel.type = type;
  voxel.emissive = emissive;
  for (FaceProps& face : voxel.faces) {
    face = fill;
  }

  if (OverlapsAny(voxel.Bounds())) {
    return std::nullopt;
  }

  voxels_.emplace(voxel.id, voxel);
  IndexInsert(voxel.id, voxel.Bounds());
  BindBody(voxel.id, type, extent);
  WakeRiders(voxel.Bounds(), voxel.Bounds());
  changes_.push_back(
      WorldChange{ChangeKind::Created, voxel.id, voxel.Bounds()});
  NoteLightChange(voxel.Bounds());
  ++next_id_;
  return voxel.id;
}

bool World::RemoveVoxel(VoxelId id) {
  const auto it = voxels_.find(id);
  if (it == voxels_.end()) {
    return false;
  }

  IndexErase(id, it->second.Bounds());
  UnbindBody(id);
  const Aabb removed_bounds = it->second.Bounds();
  changes_.push_back(WorldChange{ChangeKind::Removed, id, removed_bounds});
  voxels_.erase(it);
  WakeRiders(removed_bounds, removed_bounds);
  NoteLightChange(removed_bounds);
  return true;
}

bool World::SetFace(VoxelId id, FaceDir face, FaceProps props) {
  const auto it = voxels_.find(id);
  if (it == voxels_.end()) {
    return false;
  }

  it->second.faces[static_cast<int>(face)] = props;
  changes_.push_back(
      WorldChange{ChangeKind::FaceChanged, id, it->second.Bounds()});
  return true;
}

bool World::SetEditGrid(int level) {
  const int size = SizeCodeFromLevel(level);
  if (size == 0) {
    return false;
  }
  grid_.size = size;
  return true;
}

bool World::SetMass(VoxelId id, double mass) {
  if (mass <= 0.0 || IsStatic(id)) {
    return false;
  }
  const Voxel* voxel = Find(id);
  if (voxel == nullptr) {
    return false;
  }
  const auto entity = impl_->entities.find(id);
  if (entity == impl_->entities.end()) {
    return false;
  }
  const int extent = voxel->Extent();
  if (extent <= 0) {
    return false;
  }
  const double volume = VolumeM3(extent);
  if (volume <= 0.0) {
    return false;
  }
  const double density = mass / volume;
  impl_->registry.get<Density>(entity->second).value = density;
  impl_->registry.get<Mass>(entity->second).value = mass;
  return true;
}

bool World::SetFriction(VoxelId id, double friction) {
  if (friction < 0.0) {
    return false;
  }
  const auto entity = impl_->entities.find(id);
  if (entity == impl_->entities.end() ||
      !impl_->registry.all_of<Friction>(entity->second)) {
    return false;
  }
  impl_->registry.get<Friction>(entity->second).value = friction;
  impl_->registry.get<Friction>(entity->second).kinetic = friction;
  return true;
}

bool World::Push(VoxelId id, Vec3i delta) {
  std::vector<VoxelId> moved;
  return PushChain(id, delta, moved);
}

bool World::GatherPushChain(VoxelId id, Vec3i delta,
                           std::vector<VoxelId>& group) const {
  group.clear();
  if (!IsGridStep(delta) || voxels_.find(id) == voxels_.end()) {
    return false;
  }
  if (IsStatic(id)) {
    return false;
  }

  std::unordered_set<VoxelId> in_group;
  std::vector<VoxelId> queue{id};
  in_group.insert(id);

  while (!queue.empty()) {
    const VoxelId current = queue.back();
    queue.pop_back();
    group.push_back(current);

    const Voxel& voxel = voxels_.at(current);
    const Aabb dest = Shift(voxel.Bounds(), delta);
    if (dest.min.y < 0) {
      group.clear();
      return false;
    }

    std::vector<VoxelId> candidates;
    CollectOverlapping(dest, candidates);
    for (const VoxelId other_id : candidates) {
      if (other_id == current || in_group.count(other_id) != 0) {
        continue;
      }
      const Voxel& other = voxels_.at(other_id);
      if (Overlaps(dest, other.Bounds())) {
        if (IsStatic(other_id)) {
          group.clear();
          return false;
        }
        in_group.insert(other_id);
        queue.push_back(other_id);
      }
    }
  }

  for (const VoxelId moved_id : group) {
    const Vec3i next = voxels_.at(moved_id).origin + delta;
    if (!IsOnGrid(next)) {
      group.clear();
      return false;
    }
  }
  return true;
}

bool World::ShiftOccupancy(const std::vector<VoxelId>& group, Vec3i delta) {
  if (!IsGridStep(delta) || group.empty()) {
    return false;
  }

  std::unordered_set<VoxelId> in_group(group.begin(), group.end());
  for (const VoxelId moved_id : group) {
    const auto found = voxels_.find(moved_id);
    if (found == voxels_.end() || IsStatic(moved_id)) {
      return false;
    }
    const Vec3i next = found->second.origin + delta;
    if (!IsOnGrid(next)) {
      return false;
    }
    const Aabb dest = Shift(found->second.Bounds(), delta);
    if (dest.min.y < 0) {
      return false;
    }
    std::vector<VoxelId> candidates;
    CollectOverlapping(dest, candidates);
    for (const VoxelId other_id : candidates) {
      if (in_group.count(other_id) != 0) {
        continue;
      }
      if (Overlaps(dest, voxels_.at(other_id).Bounds())) {
        return false;
      }
    }
  }

  for (const VoxelId moved_id : group) {
    Voxel& voxel = voxels_.at(moved_id);
    const Aabb old_bounds = voxel.Bounds();
    IndexErase(moved_id, old_bounds);
    voxel.origin = voxel.origin + delta;
    IndexInsert(moved_id, voxel.Bounds());
    WakeBody(moved_id);
    WakeRiders(old_bounds, voxel.Bounds());
    const Aabb moved_bounds = Union(old_bounds, voxel.Bounds());
    changes_.push_back(WorldChange{ChangeKind::Moved, moved_id, moved_bounds});
    NoteLightChange(moved_bounds);
  }
  return true;
}

bool World::PushChain(VoxelId id, Vec3i delta, std::vector<VoxelId>& moved) {
  moved.clear();
  std::vector<VoxelId> group;
  if (!GatherPushChain(id, delta, group) || !ShiftOccupancy(group, delta)) {
    return false;
  }
  moved = std::move(group);
  return true;
}

std::optional<std::vector<VoxelId>> World::Split(VoxelId id) {
  const Voxel* found = Find(id);
  if (found == nullptr) {
    return std::nullopt;
  }

  if (!IsSplittable(id)) {
    return std::nullopt;
  }

  const Voxel parent = *found;
  const int child_extent = parent.Extent() / 2;
  const int child_size = parent.size * 2;
  if (child_extent <= 0 || !IsPowerOfTwoSize(child_size) ||
      voxels_.size() + 7 > static_cast<std::size_t>(kMaxVoxelCount)) {
    return std::nullopt;
  }

  const std::optional<BodyState> parent_body = BodyOf(parent.id);
  StepRemainder parent_remainder{};
  if (const auto parent_entity = impl_->entities.find(parent.id);
      parent_entity != impl_->entities.end() &&
      impl_->registry.all_of<StepRemainder>(parent_entity->second)) {
    parent_remainder =
        impl_->registry.get<StepRemainder>(parent_entity->second);
  }
  std::vector<Voxel> children;
  children.reserve(8);
  for (const Vec3i origin : OctetOrigins(parent.origin, child_extent)) {
    Voxel child;
    child.origin = origin;
    child.size = child_size;
    child.type = parent.type;
    child.emissive = parent.emissive;
    for (int face = 0; face < kFaceCount; ++face) {
      child.faces[face] = parent.faces[face];
    }
    children.push_back(child);
  }

  RemoveVoxel(parent.id);
  std::vector<VoxelId> ids;
  ids.reserve(children.size());
  for (Voxel& child : children) {
    const VoxelId child_id = Insert(child);
    ids.push_back(child_id);
    if (!parent_body.has_value()) {
      continue;
    }
    const auto entity = impl_->entities.find(child_id);
    if (entity == impl_->entities.end()) {
      continue;
    }
    if (impl_->registry.all_of<Density>(entity->second)) {
      impl_->registry.get<Density>(entity->second).value = parent_body->density;
    }
    if (impl_->registry.all_of<Mass>(entity->second)) {
      impl_->registry.get<Mass>(entity->second).value =
          MassFromDensity(parent_body->density, child_extent);
    }
    if (impl_->registry.all_of<Friction>(entity->second)) {
      impl_->registry.get<Friction>(entity->second).value =
          parent_body->friction;
      impl_->registry.get<Friction>(entity->second).kinetic =
          parent_body->kinetic_friction;
    }
    if (impl_->registry.all_of<Velocity>(entity->second)) {
      Velocity& velocity = impl_->registry.get<Velocity>(entity->second);
      velocity.x = parent_body->vx;
      velocity.y = parent_body->vy;
      velocity.z = parent_body->vz;
    }
    if (impl_->registry.all_of<PrevHoriz>(entity->second)) {
      PrevHoriz& prev = impl_->registry.get<PrevHoriz>(entity->second);
      prev.x = parent_body->vx;
      prev.z = parent_body->vz;
    }
    if (impl_->registry.all_of<StepRemainder>(entity->second)) {
      impl_->registry.get<StepRemainder>(entity->second) = parent_remainder;
    }
  }
  return ids;
}

std::optional<VoxelId> World::Merge(VoxelId id) {
  const Voxel* found = Find(id);
  if (found == nullptr) {
    return std::nullopt;
  }

  const Voxel seed = *found;
  const int parent_size = seed.size / 2;
  if (!IsPowerOfTwoSize(parent_size)) {
    return std::nullopt;
  }

  const int child_extent = seed.Extent();
  std::optional<Vec3i> parent_origin;
  int matches = 0;
  for (int dy = 0; dy < 2; ++dy) {
    for (int dz = 0; dz < 2; ++dz) {
      for (int dx = 0; dx < 2; ++dx) {
        const Vec3i candidate{seed.origin.x - dx * child_extent,
                              seed.origin.y - dy * child_extent,
                              seed.origin.z - dz * child_extent};
        bool complete = true;
        for (const Vec3i origin : OctetOrigins(candidate, child_extent)) {
          const Voxel* child = FindExact(origin, seed.size);
          if (child == nullptr) {
            complete = false;
            break;
          }
        }
        if (!complete) {
          continue;
        }
        parent_origin = candidate;
        ++matches;
      }
    }
  }
  if (matches != 1 || !parent_origin.has_value()) {
    return std::nullopt;
  }

  Voxel parent;
  parent.origin = *parent_origin;
  parent.size = parent_size;
  parent.type = seed.type;
  parent.emissive = seed.emissive;
  const std::array<Vec3i, 8> origins =
      OctetOrigins(parent.origin, child_extent);
  std::array<const Voxel*, 8> children{};
  std::array<BodyState, 8> child_bodies{};
  for (std::size_t i = 0; i < origins.size(); ++i) {
    children[i] = FindExact(origins[i], seed.size);
    if (children[i] == nullptr || children[i]->type != seed.type ||
        !SameEmissive(children[i]->emissive, seed.emissive)) {
      return std::nullopt;
    }
    const std::optional<BodyState> body = BodyOf(children[i]->id);
    if (!body.has_value()) {
      return std::nullopt;
    }
    child_bodies[i] = *body;
  }

  const BodyState& sample_body = child_bodies.front();
  double mass_sum = 0.0;
  for (const BodyState& body : child_bodies) {
    if (body.is_static != sample_body.is_static ||
        body.splittable != sample_body.splittable) {
      return std::nullopt;
    }
    if (body.vx != sample_body.vx || body.vy != sample_body.vy ||
        body.vz != sample_body.vz) {
      return std::nullopt;
    }
    mass_sum += body.mass;
  }

  for (int face = 0; face < kFaceCount; ++face) {
    const FaceDir dir = static_cast<FaceDir>(face);
    const Voxel* sample = nullptr;
    for (const Voxel* child : children) {
      if (!FaceOnParentBoundary(*child, parent, dir)) {
        continue;
      }
      if (sample == nullptr) {
        sample = child;
        parent.faces[face] = child->faces[face];
        continue;
      }
      if (!SameFace(sample->faces[face], child->faces[face])) {
        return std::nullopt;
      }
    }
    if (sample == nullptr) {
      return std::nullopt;
    }
  }

  for (const Voxel* child : children) {
    RemoveVoxel(child->id);
  }
  const VoxelId parent_id = Insert(parent);
  const auto entity = impl_->entities.find(parent_id);
  if (entity != impl_->entities.end()) {
    if (impl_->registry.all_of<Mass>(entity->second)) {
      impl_->registry.get<Mass>(entity->second).value = mass_sum;
      const int extent = parent.Extent();
      if (extent > 0 && impl_->registry.all_of<Density>(entity->second)) {
        const double volume = VolumeM3(extent);
        if (volume > 0.0) {
          impl_->registry.get<Density>(entity->second).value = mass_sum / volume;
        }
      }
    }
    if (impl_->registry.all_of<Friction>(entity->second)) {
      impl_->registry.get<Friction>(entity->second).value =
          sample_body.friction;
      impl_->registry.get<Friction>(entity->second).kinetic =
          sample_body.kinetic_friction;
    }
    if (impl_->registry.all_of<Velocity>(entity->second)) {
      Velocity& velocity = impl_->registry.get<Velocity>(entity->second);
      velocity.x = sample_body.vx;
      velocity.y = sample_body.vy;
      velocity.z = sample_body.vz;
    }
    if (impl_->registry.all_of<PrevHoriz>(entity->second)) {
      PrevHoriz& prev = impl_->registry.get<PrevHoriz>(entity->second);
      prev.x = sample_body.vx;
      prev.z = sample_body.vz;
    }
  }
  return parent_id;
}

int World::ApplyImpactEnergy(VoxelId id, double energy, int depth_left) {
  const Voxel* voxel = Find(id);
  if (voxel == nullptr || depth_left <= 0 || !IsSplittable(id)) {
    return 0;
  }
  const double threshold = FractureThreshold(voxel->type, voxel->Extent());
  if (threshold <= 0.0 || energy + 1.0e-9 < threshold) {
    return 0;
  }
  const std::optional<std::vector<VoxelId>> children = Split(id);
  if (!children.has_value()) {
    return 0;
  }
  const double leftover = energy - threshold;
  const double child_energy =
      leftover / static_cast<double>(children->size());
  int applied = 1;
  for (const VoxelId child : *children) {
    applied = std::max(applied,
                       1 + ApplyImpactEnergy(child, child_energy, depth_left - 1));
  }
  return applied;
}

int World::Impact(VoxelId id, int force) {
  const Voxel* voxel = Find(id);
  if (force < 1 || voxel == nullptr) {
    return 0;
  }
  if (force > kMaxImpactForce) {
    force = kMaxImpactForce;
  }
  const double threshold = FractureThreshold(voxel->type, voxel->Extent());
  if (threshold <= 0.0) {
    return 0;
  }
  // Force N applies N times the aimed voxel threshold and N depth steps.
  return ApplyImpactEnergy(id, static_cast<double>(force) * threshold, force);
}

const Voxel* World::Find(VoxelId id) const {
  const auto it = voxels_.find(id);
  return it == voxels_.end() ? nullptr : &it->second;
}

const Voxel* World::OccupantAt(Vec3i point) const {
  std::vector<VoxelId> candidates;
  CollectOverlapping(Aabb{point, Vec3i{point.x + 1, point.y + 1, point.z + 1}},
                     candidates);
  for (const VoxelId id : candidates) {
    const Voxel& voxel = voxels_.at(id);
    if (Contains(voxel.Bounds(), point)) {
      return &voxel;
    }
  }
  return nullptr;
}

std::vector<Voxel> World::All() const {
  std::vector<Voxel> voxels;
  voxels.reserve(voxels_.size());
  for (const auto& [_, voxel] : voxels_) {
    voxels.push_back(voxel);
  }
  return voxels;
}

std::vector<Voxel> World::Overlapping(const Aabb& box) const {
  std::vector<VoxelId> ids;
  CollectOverlapping(box, ids);
  std::vector<Voxel> voxels;
  voxels.reserve(ids.size());
  for (const VoxelId id : ids) {
    const Voxel& voxel = voxels_.at(id);
    if (Overlaps(voxel.Bounds(), box)) {
      voxels.push_back(voxel);
    }
  }
  return voxels;
}

std::vector<WorldChange> World::DrainChanges() {
  std::vector<WorldChange> changes = std::move(changes_);
  changes_.clear();
  return changes;
}

bool World::OverlapsAny(const Aabb& box, VoxelId ignore) const {
  if (box.min.x >= box.max.x || box.min.y >= box.max.y ||
      box.min.z >= box.max.z) {
    return false;
  }
  const int min_x = FloorDiv(box.min.x, kOverlapCell);
  const int min_y = FloorDiv(box.min.y, kOverlapCell);
  const int min_z = FloorDiv(box.min.z, kOverlapCell);
  const int max_x = FloorDiv(box.max.x - 1, kOverlapCell);
  const int max_y = FloorDiv(box.max.y - 1, kOverlapCell);
  const int max_z = FloorDiv(box.max.z - 1, kOverlapCell);
  for (int z = min_z; z <= max_z; ++z) {
    for (int y = min_y; y <= max_y; ++y) {
      for (int x = min_x; x <= max_x; ++x) {
        const auto bucket = buckets_.find(CellKey(x, y, z));
        if (bucket == buckets_.end()) {
          continue;
        }
        for (const BucketEntry& entry : bucket->second) {
          if (entry.id != ignore && Overlaps(entry.bounds, box)) {
            return true;
          }
        }
      }
    }
  }
  return false;
}

const Voxel* World::FindExact(Vec3i origin, int size) const {
  std::vector<VoxelId> ids;
  CollectOverlapping(
      Aabb{origin, Vec3i{origin.x + 1, origin.y + 1, origin.z + 1}}, ids);
  for (const VoxelId id : ids) {
    const Voxel& voxel = voxels_.at(id);
    if (voxel.size == size && voxel.origin.x == origin.x &&
        voxel.origin.y == origin.y && voxel.origin.z == origin.z) {
      return &voxel;
    }
  }
  return nullptr;
}

std::optional<BodyState> World::BodyOf(VoxelId id) const {
  const Voxel* voxel = Find(id);
  const auto entity = impl_->entities.find(id);
  if (voxel == nullptr || entity == impl_->entities.end()) {
    return std::nullopt;
  }

  BodyState body;
  body.type = voxel->type;
  body.is_static = impl_->registry.all_of<Static>(entity->second);
  body.splittable = impl_->registry.all_of<Splittable>(entity->second);
  if (const Density* density =
          impl_->registry.try_get<Density>(entity->second)) {
    body.density = density->value;
  }
  if (const Mass* mass = impl_->registry.try_get<Mass>(entity->second)) {
    body.mass = mass->value;
  }
  if (const Friction* friction =
          impl_->registry.try_get<Friction>(entity->second)) {
    body.friction = friction->value;
    body.kinetic_friction = friction->kinetic;
  }
  if (const Velocity* velocity =
          impl_->registry.try_get<Velocity>(entity->second)) {
    body.vx = velocity->x;
    body.vy = velocity->y;
    body.vz = velocity->z;
  }
  return body;
}

VoxelId World::Insert(Voxel voxel) {
  voxel.id = next_id_;
  if (!IsKnownVoxelType(voxel.type)) {
    voxel.type = VoxelTypeId::Plain;
  }
  voxels_.emplace(voxel.id, voxel);
  IndexInsert(voxel.id, voxel.Bounds());
  BindBody(voxel.id, voxel.type, voxel.Extent());
  WakeRiders(voxel.Bounds(), voxel.Bounds());
  changes_.push_back(
      WorldChange{ChangeKind::Created, voxel.id, voxel.Bounds()});
  NoteLightChange(voxel.Bounds());
  ++next_id_;
  return voxel.id;
}

void World::BindBody(VoxelId id, VoxelTypeId type, int extent) {
  const entt::entity entity = impl_->registry.create();
  impl_->entities[id] = entity;
  impl_->registry.emplace<VoxelBody>(entity, VoxelBody{id});

  const double density = DensityOf(type);
  impl_->registry.emplace<Density>(entity, Density{density});
  impl_->registry.emplace<Mass>(entity, Mass{MassFromDensity(density, extent)});
  impl_->registry.emplace<Velocity>(entity);
  impl_->registry.emplace<PrevHoriz>(entity);

  if (type == VoxelTypeId::Ground) {
    impl_->registry.emplace<Static>(entity);
    impl_->registry.emplace<Friction>(
        entity, Friction{kGroundFriction, kGroundKineticFriction});
    return;
  }

  const double friction =
      type == VoxelTypeId::Crate ? kCrateFriction : kPlainFriction;
  const double kinetic = type == VoxelTypeId::Crate ? kCrateKineticFriction
                                                    : kPlainKineticFriction;
  impl_->registry.emplace<Splittable>(entity);
  impl_->registry.emplace<Friction>(entity, Friction{friction, kinetic});
  impl_->registry.emplace<StepRemainder>(entity);
  WakeBody(id);
}

void World::UnbindBody(VoxelId id) {
  const auto entity = impl_->entities.find(id);
  if (entity == impl_->entities.end()) {
    return;
  }
  impl_->registry.destroy(entity->second);
  impl_->entities.erase(entity);
  impl_->awake.erase(id);
}

void World::WakeBody(VoxelId id) { impl_->awake.insert(id); }

void World::WakeRiders(const Aabb& before, const Aabb& after) {
  Aabb layer = Union(before, after);
  layer.min.y = std::min(before.max.y, after.max.y);
  layer.max.y += kGridStep;
  std::vector<VoxelId> riders;
  CollectOverlapping(layer, riders);
  for (const VoxelId rider : riders) {
    if (!IsStatic(rider)) {
      WakeBody(rider);
    }
  }
}

bool World::IsStatic(VoxelId id) const {
  const auto entity = impl_->entities.find(id);
  return entity != impl_->entities.end() &&
         impl_->registry.all_of<Static>(entity->second);
}

bool World::IsSplittable(VoxelId id) const {
  const auto entity = impl_->entities.find(id);
  return entity != impl_->entities.end() &&
         impl_->registry.all_of<Splittable>(entity->second);
}

void World::IndexInsert(VoxelId id, const Aabb& box) {
  const int min_x = FloorDiv(box.min.x, kOverlapCell);
  const int min_y = FloorDiv(box.min.y, kOverlapCell);
  const int min_z = FloorDiv(box.min.z, kOverlapCell);
  const int max_x = FloorDiv(box.max.x - 1, kOverlapCell);
  const int max_y = FloorDiv(box.max.y - 1, kOverlapCell);
  const int max_z = FloorDiv(box.max.z - 1, kOverlapCell);
  for (int z = min_z; z <= max_z; ++z) {
    for (int y = min_y; y <= max_y; ++y) {
      for (int x = min_x; x <= max_x; ++x) {
        buckets_[CellKey(x, y, z)].push_back(BucketEntry{id, box});
      }
    }
  }
}

void World::IndexErase(VoxelId id, const Aabb& box) {
  const int min_x = FloorDiv(box.min.x, kOverlapCell);
  const int min_y = FloorDiv(box.min.y, kOverlapCell);
  const int min_z = FloorDiv(box.min.z, kOverlapCell);
  const int max_x = FloorDiv(box.max.x - 1, kOverlapCell);
  const int max_y = FloorDiv(box.max.y - 1, kOverlapCell);
  const int max_z = FloorDiv(box.max.z - 1, kOverlapCell);
  for (int z = min_z; z <= max_z; ++z) {
    for (int y = min_y; y <= max_y; ++y) {
      for (int x = min_x; x <= max_x; ++x) {
        auto bucket = buckets_.find(CellKey(x, y, z));
        if (bucket == buckets_.end()) {
          continue;
        }
        std::vector<BucketEntry>& entries = bucket->second;
        for (BucketEntry& entry : entries) {
          if (entry.id == id) {
            entry = entries.back();
            entries.pop_back();
            break;
          }
        }
        if (entries.empty()) {
          buckets_.erase(bucket);
        }
      }
    }
  }
}

void World::CollectOverlapping(const Aabb& box,
                               std::vector<VoxelId>& ids) const {
  ids.clear();
  if (box.min.x >= box.max.x || box.min.y >= box.max.y ||
      box.min.z >= box.max.z) {
    return;
  }
  const int min_x = FloorDiv(box.min.x, kOverlapCell);
  const int min_y = FloorDiv(box.min.y, kOverlapCell);
  const int min_z = FloorDiv(box.min.z, kOverlapCell);
  const int max_x = FloorDiv(box.max.x - 1, kOverlapCell);
  const int max_y = FloorDiv(box.max.y - 1, kOverlapCell);
  const int max_z = FloorDiv(box.max.z - 1, kOverlapCell);
  const long long cells = static_cast<long long>(max_x - min_x + 1) *
                          static_cast<long long>(max_y - min_y + 1) *
                          static_cast<long long>(max_z - min_z + 1);
  const auto collect = [&box, &ids](const std::vector<BucketEntry>& bucket) {
    for (const BucketEntry& entry : bucket) {
      if (Overlaps(entry.bounds, box)) {
        ids.push_back(entry.id);
      }
    }
  };
  if (cells > 4096) {
    for (const auto& [_, bucket] : buckets_) {
      collect(bucket);
    }
  } else {
    for (int z = min_z; z <= max_z; ++z) {
      for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
          const auto bucket = buckets_.find(CellKey(x, y, z));
          if (bucket != buckets_.end()) {
            collect(bucket->second);
          }
        }
      }
    }
  }
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

}  // namespace glfw_learn::domain
