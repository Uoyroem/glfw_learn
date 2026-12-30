#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace glfw_learn::domain {

// Size code is a power of two. Level 1 is size 2, level 2 is size 4, and so on.
// A larger size code is a smaller voxel: extent = kGridResolution / size.
inline constexpr int kMinVoxelSize = 2;
// Six levels now: size 2 through 64. Later seven levels raise this to 128.
inline constexpr int kMaxVoxelSize = 64;
inline constexpr int kGridResolution = kMaxVoxelSize;
inline constexpr int kMaxVoxelLevel = 6;
// One cell of the current grid. A later 6→7 step doubles stored cell origins.
inline constexpr int kGridStep = 1;
// Buttons 1/2/3 are 1/2/3 split-depth steps of the aimed voxel threshold.
inline constexpr int kMaxImpactForce = 3;
// Budget. A full split of one level-1 cube down to the finest cell is promised
// only at six levels and fits under this cap.
inline constexpr int kMaxVoxelCount = 65536;

// Level 1 is 0.5 m, so 1 m is kGridResolution cells. This follows the grid and
// is not a permanent cell size.
inline constexpr double kLevel1Meters = 0.5;
inline constexpr int kCellsPerMeter = kGridResolution;

inline constexpr double CellsFromMeters(double meters) {
  return meters * static_cast<double>(kCellsPerMeter);
}

inline constexpr double MetersFromCells(double cells) {
  return cells / static_cast<double>(kCellsPerMeter);
}

inline constexpr int CellsFromMetersRounded(double meters) {
  return static_cast<int>(CellsFromMeters(meters) + 0.5);
}

// Presentation section and overlap hash are stored in meters so a later
// resolution change converts them with the grid.
inline constexpr double kSectionMeters = 4.0;
inline constexpr double kOverlapMeters = 0.125;
inline constexpr int kOverlapCell = CellsFromMetersRounded(kOverlapMeters);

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
inline constexpr int kMaxLightSamplesPerFace = 16;
inline constexpr int kLightMax = 1000;
inline constexpr double kLampCutoffMeters = 4.0;
inline constexpr double kLampMinMeters = 0.25;
// Half of max at 1 m: intensity / r^2 = 0.5 when r = 1.
inline constexpr double kLampIntensity = 0.5;
inline constexpr double kAmbientIntensity = 0.05 * kLampIntensity;
inline constexpr double kSunIrradiance = 0.70;
inline constexpr double kSunDirX = 0.35;
inline constexpr double kSunDirY = 0.85;
inline constexpr double kSunDirZ = 0.25;
inline constexpr double kSunRayMeters = 50.0;
inline constexpr int kMaxLightReachCells =
    CellsFromMetersRounded(kLampCutoffMeters);

struct Emissive {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t level = 0;
};

struct LightRgb {
  std::uint16_t r = 0;
  std::uint16_t g = 0;
  std::uint16_t b = 0;
};

inline bool SameEmissive(Emissive a, Emissive b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.level == b.level;
}

using VoxelId = std::uint32_t;

enum class VoxelTypeId : std::uint8_t {
  Plain = 0,
  Ground = 1,
  Crate = 2,
};

inline constexpr double kGravityMps2 = 9.81;
inline constexpr double kPushAccelMps2 = 3.0;
inline constexpr double kSharpPushAccelMps2 = 14.0;
inline constexpr double kLiftAccelMps2 = 14.0;
inline constexpr double kSharpPushSeconds = 0.18;
inline constexpr double kPlainClampAccelMps2 = 12.0;
inline constexpr double kCrateClampAccelMps2 = 14.0;
inline constexpr double kGroundClampAccelMps2 = 16.0;

inline constexpr double kGravity = CellsFromMeters(kGravityMps2);
inline constexpr double kPushAccel = CellsFromMeters(kPushAccelMps2);
inline constexpr double kSharpPushAccel = CellsFromMeters(kSharpPushAccelMps2);
inline constexpr double kLiftAccel = CellsFromMeters(kLiftAccelMps2);
inline constexpr double kPlainDensity = 700.0;
inline constexpr double kCrateDensity = 500.0;
inline constexpr double kGroundDensity = 1500.0;
inline constexpr double kPlainFriction = 0.55;
inline constexpr double kPlainKineticFriction = 0.40;
inline constexpr double kCrateFriction = 0.70;
inline constexpr double kCrateKineticFriction = 0.50;
inline constexpr double kGroundFriction = 0.80;
inline constexpr double kGroundKineticFriction = 0.60;
inline constexpr double kPlainFractureJpm3 = 16000.0;
inline constexpr double kCrateFractureJpm3 = 12000.0;
inline constexpr double kMaxSpeedMps = 20.0;
inline constexpr double kMaxSpeed = CellsFromMeters(kMaxSpeedMps);
inline constexpr int kMaxPushStepsPerFrame = 64;
inline constexpr int kMaxFallStepsPerFrame = 48;

inline constexpr double kCameraSpeedMps = 3.0;
inline constexpr double kCameraNearMeters = 0.05;
inline constexpr double kCameraFarMeters = 50.0;
inline constexpr double kAimMeters = 20.0;

inline bool IsKnownVoxelType(VoxelTypeId type) {
  return type == VoxelTypeId::Plain || type == VoxelTypeId::Ground ||
         type == VoxelTypeId::Crate;
}

inline double DensityOf(VoxelTypeId type) {
  if (type == VoxelTypeId::Crate) {
    return kCrateDensity;
  }
  if (type == VoxelTypeId::Ground) {
    return kGroundDensity;
  }
  return kPlainDensity;
}

inline double ClampAccelMps2Of(VoxelTypeId type) {
  if (type == VoxelTypeId::Crate) {
    return kCrateClampAccelMps2;
  }
  if (type == VoxelTypeId::Ground) {
    return kGroundClampAccelMps2;
  }
  return kPlainClampAccelMps2;
}

inline double FractureEnergyOf(VoxelTypeId type) {
  if (type == VoxelTypeId::Crate) {
    return kCrateFractureJpm3;
  }
  if (type == VoxelTypeId::Ground) {
    return 0.0;
  }
  return kPlainFractureJpm3;
}

inline double VolumeM3(int extent) {
  const double meters = MetersFromCells(static_cast<double>(extent));
  return meters * meters * meters;
}

inline double MassFromDensity(double density, int extent) {
  return density * VolumeM3(extent);
}

inline double FractureThreshold(VoxelTypeId type, int extent) {
  return FractureEnergyOf(type) * VolumeM3(extent);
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
  if (level < 1 || level > kMaxVoxelLevel) {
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
  return extent > 0 ? MetersFromCells(static_cast<double>(extent)) : 0.0;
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
