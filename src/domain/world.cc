#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {

std::optional<VoxelId> World::AddVoxel(Vec3i origin, int size, FaceProps fill) {
  if (!IsPowerOfTwoSize(size) || !IsAligned(origin, size)) {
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

bool World::SetEditGrid(int size) {
  if (!IsPowerOfTwoSize(size)) {
    return false;
  }
  grid_.size = size;
  return true;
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
