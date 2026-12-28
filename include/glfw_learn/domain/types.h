#pragma once

#include <algorithm>
#include <cstdint>

namespace glfw_learn::domain {

// Finest voxel / physics step. Subdivision cannot go below this.
inline constexpr int kMinVoxelSize = 2;
// Largest voxel and edit-grid size. Raise to 8192 when the world needs it.
inline constexpr int kMaxVoxelSize = 4096;
inline constexpr int kGridStep = kMinVoxelSize;

struct Vec3i {
  int x = 0;
  int y = 0;
  int z = 0;
};

struct Aabb {
  Vec3i min{};
  Vec3i max{};  // exclusive
};

inline Vec3i operator+(Vec3i a, Vec3i b) {
  return Vec3i{a.x + b.x, a.y + b.y, a.z + b.z};
}

inline bool Overlaps(const Aabb& a, const Aabb& b) {
  return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y &&
         a.max.y > b.min.y && a.min.z < b.max.z && a.max.z > b.min.z;
}

inline Aabb Shift(const Aabb& box, Vec3i delta) {
  return Aabb{box.min + delta, box.max + delta};
}

inline Aabb Union(const Aabb& a, const Aabb& b) {
  return Aabb{Vec3i{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y),
                    std::min(a.min.z, b.min.z)},
              Vec3i{std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y),
                    std::max(a.max.z, b.max.z)}};
}

inline bool Contains(const Aabb& box, Vec3i point) {
  return point.x >= box.min.x && point.x < box.max.x && point.y >= box.min.y &&
         point.y < box.max.y && point.z >= box.min.z && point.z < box.max.z;
}

enum class FaceDir : std::uint8_t {
  Front = 0,  // +Z
  Back,       // -Z
  Top,        // +Y
  Bottom,     // -Y
  Right,      // +X
  Left        // -X
};

inline constexpr int kFaceCount = 6;

struct FaceProps {
  std::uint8_t r = 0;
  std::uint8_t g = 255;
  std::uint8_t b = 0;
  std::uint8_t a = 255;
  std::uint8_t light = 255;
};

using VoxelId = std::uint32_t;

inline bool IsPowerOfTwoSize(int size) {
  return size >= kMinVoxelSize && size <= kMaxVoxelSize &&
         (size & (size - 1)) == 0;
}

inline bool IsAligned(Vec3i origin, int size) {
  return size > 0 && origin.x % size == 0 && origin.y % size == 0 &&
         origin.z % size == 0;
}

inline bool IsOnGrid(Vec3i origin) { return IsAligned(origin, kGridStep); }

inline bool IsGridStep(Vec3i delta) {
  const int ax = delta.x < 0 ? -delta.x : delta.x;
  const int ay = delta.y < 0 ? -delta.y : delta.y;
  const int az = delta.z < 0 ? -delta.z : delta.z;
  const int axes = (ax != 0 ? 1 : 0) + (ay != 0 ? 1 : 0) + (az != 0 ? 1 : 0);
  return axes == 1 && ax + ay + az == kGridStep;
}

struct Voxel {
  VoxelId id = 0;
  Vec3i origin{};
  int size = 2;
  FaceProps faces[kFaceCount]{};

  Aabb Bounds() const {
    return Aabb{origin, Vec3i{origin.x + size, origin.y + size, origin.z + size}};
  }
};

struct EditGrid {
  int size = 2;
};

enum class ChangeKind { Created, Removed, FaceChanged, Moved };

struct WorldChange {
  ChangeKind kind = ChangeKind::Created;
  VoxelId id = 0;
  Aabb bounds{};
};

}  // namespace glfw_learn::domain
