#pragma once

#include <cstdint>

namespace glfw_learn::domain {

struct Vec3i {
  int x = 0;
  int y = 0;
  int z = 0;
};

struct Aabb {
  Vec3i min{};
  Vec3i max{};  // exclusive
};

inline bool Overlaps(const Aabb& a, const Aabb& b) {
  return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y &&
         a.max.y > b.min.y && a.min.z < b.max.z && a.max.z > b.min.z;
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
  return size >= 2 && (size & (size - 1)) == 0;
}

inline bool IsAligned(Vec3i origin, int size) {
  return size > 0 && origin.x % size == 0 && origin.y % size == 0 &&
         origin.z % size == 0;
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

enum class ChangeKind { Created, Removed, FaceChanged };

struct WorldChange {
  ChangeKind kind = ChangeKind::Created;
  VoxelId id = 0;
  Aabb bounds{};
};

}  // namespace glfw_learn::domain
