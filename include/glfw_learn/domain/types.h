#pragma once

#include <algorithm>
#include <cstdint>

namespace glfw_learn::domain {

// Size code is a power of two. Level 1 is size 2, level 2 is size 4, and so on.
// A larger size code is a smaller voxel: extent = kGridResolution / size.
inline constexpr int kMinVoxelSize = 2;
// Grid resolution and finest size code. Raise to 8192 when the world needs it.
inline constexpr int kMaxVoxelSize = 4096;
inline constexpr int kGridResolution = kMaxVoxelSize;
// One unit of the 4096 grid. Small steps make movement look smooth.
inline constexpr int kGridStep = 1;
// One force unit splits the hit voxel one level deeper. The cap keeps one
// strike from exploding into an unbounded fragment count.
inline constexpr int kMaxImpactForce = 4;
// Hard cap so repeated strikes cannot fill a level-1 cube with billions of
// level-12 fragments. One force-4 strike makes 4096 voxels and still fits.
inline constexpr int kMaxVoxelCount = 8192;
// Spatial hash cell for overlap queries. Large enough that a size-2 voxel
// covers only a few cells.
inline constexpr int kOverlapCell = 512;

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

inline constexpr int kMaxLightLevel = 15;
inline constexpr int kLightStepCells = 256;
inline constexpr int kAmbientLight = 4;
inline constexpr int kMaxLightReachCells = kMaxLightLevel * kLightStepCells;
inline constexpr int kMaxLightSamplesPerFace = 16;

struct Emissive {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t level = 0;
};

struct LightRgb {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
};

struct LightCell {
  Vec3i cell{};
  LightRgb light{};
};

inline bool SameEmissive(Emissive a, Emissive b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.level == b.level;
}

inline int SnapLightCell(int value) {
  if (value >= 0) {
    return (value / kLightStepCells) * kLightStepCells;
  }
  return -(((-value) + kLightStepCells - 1) / kLightStepCells) *
         kLightStepCells;
}

inline Vec3i SnapLightCell(Vec3i cell) {
  return Vec3i{SnapLightCell(cell.x), SnapLightCell(cell.y),
               SnapLightCell(cell.z)};
}

using VoxelId = std::uint32_t;

enum class VoxelTypeId : std::uint8_t {
  Plain = 0,
  Ground = 1,
  Crate = 2,
};

inline constexpr double kLevel1Meters = 0.5;
inline constexpr int kCellsPerMeter = kGridResolution;
inline constexpr double kGravityMps2 = 9.81;
inline constexpr double kPushAccelMps2 = 3.0;
inline constexpr double kSharpPushAccelMps2 = 14.0;
inline constexpr double kLiftAccelMps2 = 14.0;
inline constexpr double kSharpPushSeconds = 0.18;
inline constexpr double kClampAccelMps2 = 12.0;

inline constexpr double CellsFromMeters(double meters) {
  return meters * static_cast<double>(kCellsPerMeter);
}

inline constexpr double kGravity = CellsFromMeters(kGravityMps2);
inline constexpr double kPushAccel = CellsFromMeters(kPushAccelMps2);
inline constexpr double kSharpPushAccel = CellsFromMeters(kSharpPushAccelMps2);
inline constexpr double kLiftAccel = CellsFromMeters(kLiftAccelMps2);
inline constexpr double kClampAccel = CellsFromMeters(kClampAccelMps2);
inline constexpr double kPlainDensity = 1.0;
inline constexpr double kCrateDensity = 2.0;
inline constexpr double kPlainFriction = 0.55;
inline constexpr double kPlainKineticFriction = 0.40;
inline constexpr double kCrateFriction = 0.70;
inline constexpr double kCrateKineticFriction = 0.50;
inline constexpr double kGroundFriction = 0.80;
inline constexpr double kGroundKineticFriction = 0.60;
inline constexpr double kMaxSpeedMps = 20.0;
inline constexpr double kMaxSpeed = CellsFromMeters(kMaxSpeedMps);
inline constexpr int kMaxPushStepsPerFrame = 64;
inline constexpr int kMaxFallStepsPerFrame = 48;

inline bool IsKnownVoxelType(VoxelTypeId type) {
  return type == VoxelTypeId::Plain || type == VoxelTypeId::Ground ||
         type == VoxelTypeId::Crate;
}

inline double MassFromDensity(double density, int extent) {
  const double size = static_cast<double>(extent);
  return density * size * size * size;
}

struct PushIntent {
  bool active = false;
  VoxelId id = 0;
  Vec3i delta{};
  bool sharp = false;
  double dir_x = 0;
  double dir_y = 0;
  double dir_z = 0;
};

struct BodyState {
  VoxelTypeId type = VoxelTypeId::Plain;
  bool is_static = false;
  bool splittable = false;
  double density = kPlainDensity;
  double mass = 1.0;
  double friction = kPlainFriction;
  double kinetic_friction = kPlainKineticFriction;
  double vx = 0;
  double vy = 0;
  double vz = 0;
};

inline bool IsPowerOfTwoSize(int size) {
  return size >= kMinVoxelSize && size <= kMaxVoxelSize &&
         (size & (size - 1)) == 0;
}

inline int SizeCodeFromLevel(int level) {
  if (level < 1 || level > 30) {
    return 0;
  }
  const int size = 1 << level;
  return IsPowerOfTwoSize(size) ? size : 0;
}

inline int LevelFromSize(int size) {
  if (!IsPowerOfTwoSize(size)) {
    return 0;
  }
  int level = 0;
  while (size > 1) {
    size >>= 1;
    ++level;
  }
  return level;
}

inline int VoxelExtent(int size) {
  return IsPowerOfTwoSize(size) ? kGridResolution / size : 0;
}

inline double LevelExtentMeters(int level) {
  const int size = SizeCodeFromLevel(level);
  const int extent = VoxelExtent(size);
  return extent > 0 ? static_cast<double>(extent) / kCellsPerMeter : 0.0;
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
  VoxelTypeId type = VoxelTypeId::Plain;
  Emissive emissive{};
  FaceProps faces[kFaceCount]{};

  int Extent() const { return VoxelExtent(size); }

  Aabb Bounds() const {
    const int extent = Extent();
    return Aabb{origin,
                Vec3i{origin.x + extent, origin.y + extent, origin.z + extent}};
  }
};

struct EditGrid {
  int size = 2;
};

enum class ChangeKind { Created, Removed, FaceChanged, Moved, LightUpdated };

struct WorldChange {
  ChangeKind kind = ChangeKind::Created;
  VoxelId id = 0;
  Aabb bounds{};
};

}  // namespace glfw_learn::domain
