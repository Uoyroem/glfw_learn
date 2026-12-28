#include "glfw_learn/domain/world.h"

#include <algorithm>
#include <unordered_set>

namespace glfw_learn::domain {

std::optional<VoxelId> World::AddVoxel(Vec3i origin, int level, FaceProps fill) {
  const int size = SizeCodeFromLevel(level);
  const int extent = VoxelExtent(size);
  if (extent <= 0 || !IsAligned(origin, extent)) {
    return std::nullopt;
  }

  Voxel voxel;
  voxel.id = next_id_;
  voxel.origin = origin;
  voxel.size = size;
  for (FaceProps& face : voxel.faces) {
    face = fill;
  }

  if (OverlapsAny(voxel.Bounds())) {
    return std::nullopt;
  }

  voxels_.emplace(voxel.id, voxel);
  changes_.push_back(WorldChange{ChangeKind::Created, voxel.id, voxel.Bounds()});
  ++next_id_;
  return voxel.id;
}

bool World::RemoveVoxel(VoxelId id) {
  const auto it = voxels_.find(id);
  if (it == voxels_.end()) {
    return false;
  }

  changes_.push_back(
      WorldChange{ChangeKind::Removed, id, it->second.Bounds()});
  voxels_.erase(it);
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

bool World::Push(VoxelId id, Vec3i delta) {
  if (!IsGridStep(delta) || voxels_.find(id) == voxels_.end()) {
    return false;
  }

  std::vector<VoxelId> group;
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
      return false;
    }

    for (const auto& [other_id, other] : voxels_) {
      if (other_id == current || in_group.count(other_id) != 0) {
        continue;
      }
      if (Overlaps(dest, other.Bounds())) {
        in_group.insert(other_id);
        queue.push_back(other_id);
      }
    }
  }

  for (const VoxelId moved_id : group) {
    const Vec3i next = voxels_.at(moved_id).origin + delta;
    if (!IsOnGrid(next)) {
      return false;
    }
  }

  for (const VoxelId moved_id : group) {
    Voxel& voxel = voxels_.at(moved_id);
    const Aabb old_bounds = voxel.Bounds();
    voxel.origin = voxel.origin + delta;
    changes_.push_back(WorldChange{ChangeKind::Moved, moved_id,
                                   Union(old_bounds, voxel.Bounds())});
  }
  return true;
}

int World::StepGravity() {
  std::vector<VoxelId> ids;
  ids.reserve(voxels_.size());
  for (const auto& [id, _] : voxels_) {
    ids.push_back(id);
  }
  std::sort(ids.begin(), ids.end(), [this](VoxelId a, VoxelId b) {
    const Voxel& va = voxels_.at(a);
    const Voxel& vb = voxels_.at(b);
    if (va.origin.y != vb.origin.y) {
      return va.origin.y < vb.origin.y;
    }
    return a < b;
  });

  int moved = 0;
  const Vec3i down{0, -kGridStep, 0};
  for (const VoxelId id : ids) {
    if (voxels_.find(id) != voxels_.end() && Push(id, down)) {
      ++moved;
    }
  }
  return moved;
}

const Voxel* World::Find(VoxelId id) const {
  const auto it = voxels_.find(id);
  return it == voxels_.end() ? nullptr : &it->second;
}

const Voxel* World::OccupantAt(Vec3i point) const {
  for (const auto& [_, voxel] : voxels_) {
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
  std::vector<Voxel> voxels;
  for (const auto& [_, voxel] : voxels_) {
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
  for (const auto& [id, voxel] : voxels_) {
    if (id != ignore && Overlaps(voxel.Bounds(), box)) {
      return true;
    }
  }
  return false;
}

}  // namespace glfw_learn::domain
