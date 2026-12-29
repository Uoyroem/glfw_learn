#include <algorithm>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <vector>

#include "glfw_learn/domain/world.h"

namespace glfw_learn::domain {
namespace {

std::uint64_t CellKey(Vec3i cell) {
  const auto pack = [](int value) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                      0x1fffffu);
  };
  return pack(cell.x) | (pack(cell.y) << 21) | (pack(cell.z) << 42);
}

LightRgb MaxLight(LightRgb a, LightRgb b) {
  return LightRgb{std::max(a.r, b.r), std::max(a.g, b.g), std::max(a.b, b.b)};
}

bool EmptyLight(LightRgb light) {
  return light.r == 0 && light.g == 0 && light.b == 0;
}

LightRgb SeedLight(Emissive emissive) {
  const int level = std::min<int>(emissive.level, kMaxLightLevel);
  if (level <= 0) {
    return {};
  }
  return LightRgb{
      static_cast<std::uint8_t>((static_cast<int>(emissive.r) * level) / 255),
      static_cast<std::uint8_t>((static_cast<int>(emissive.g) * level) / 255),
      static_cast<std::uint8_t>((static_cast<int>(emissive.b) * level) / 255)};
}

LightRgb Decay(LightRgb light) {
  return LightRgb{static_cast<std::uint8_t>(light.r > 0 ? light.r - 1 : 0),
                  static_cast<std::uint8_t>(light.g > 0 ? light.g - 1 : 0),
                  static_cast<std::uint8_t>(light.b > 0 ? light.b - 1 : 0)};
}

Aabb Inflate(Aabb box, int amount) {
  box.min.x -= amount;
  box.min.y -= amount;
  box.min.z -= amount;
  box.max.x += amount;
  box.max.y += amount;
  box.max.z += amount;
  return box;
}

void IncludePoint(Aabb& box, Vec3i point, bool& any) {
  if (!any) {
    box = Aabb{point, Vec3i{point.x + 1, point.y + 1, point.z + 1}};
    any = true;
    return;
  }
  box.min.x = std::min(box.min.x, point.x);
  box.min.y = std::min(box.min.y, point.y);
  box.min.z = std::min(box.min.z, point.z);
  box.max.x = std::max(box.max.x, point.x + 1);
  box.max.y = std::max(box.max.y, point.y + 1);
  box.max.z = std::max(box.max.z, point.z + 1);
}

}  // namespace

void World::RebuildLight() {
  if (!light_dirty_) {
    return;
  }

  const Aabb previous_bounds = light_bounds_;
  const bool had_light = !lights_.empty();
  lights_.clear();

  struct Node {
    Vec3i cell{};
    LightRgb light{};
  };
  std::queue<Node> open;

  auto try_seed = [&](Vec3i cell, LightRgb light) {
    if (EmptyLight(light) || OccupantAt(cell) != nullptr) {
      return;
    }
    const std::uint64_t key = CellKey(cell);
    LightRgb& stored = lights_[key];
    const LightRgb next = MaxLight(stored, light);
    if (next.r == stored.r && next.g == stored.g && next.b == stored.b &&
        !EmptyLight(stored)) {
      return;
    }
    stored = next;
    open.push(Node{cell, stored});
  };

  for (const auto& [_, voxel] : voxels_) {
    const LightRgb seed = SeedLight(voxel.emissive);
    if (EmptyLight(seed)) {
      continue;
    }
    const Aabb box = voxel.Bounds();
    const int min_x = SnapLightCell(box.min.x - kLightStepCells);
    const int min_y = SnapLightCell(box.min.y - kLightStepCells);
    const int min_z = SnapLightCell(box.min.z - kLightStepCells);
    const int max_x = SnapLightCell(box.max.x + kLightStepCells);
    const int max_y = SnapLightCell(box.max.y + kLightStepCells);
    const int max_z = SnapLightCell(box.max.z + kLightStepCells);
    for (int z = min_z; z <= max_z; z += kLightStepCells) {
      for (int y = min_y; y <= max_y; y += kLightStepCells) {
        for (int x = min_x; x <= max_x; x += kLightStepCells) {
          const Vec3i cell{x, y, z};
          if (Contains(box, cell)) {
            continue;
          }
          const bool near = cell.x >= box.min.x - kLightStepCells &&
                            cell.x <= box.max.x + kLightStepCells &&
                            cell.y >= box.min.y - kLightStepCells &&
                            cell.y <= box.max.y + kLightStepCells &&
                            cell.z >= box.min.z - kLightStepCells &&
                            cell.z <= box.max.z + kLightStepCells;
          if (near) {
            try_seed(cell, seed);
          }
        }
      }
    }
  }

  const Vec3i dirs[6] = {{kLightStepCells, 0, 0}, {-kLightStepCells, 0, 0},
                         {0, kLightStepCells, 0}, {0, -kLightStepCells, 0},
                         {0, 0, kLightStepCells}, {0, 0, -kLightStepCells}};
  int visits = 0;
  constexpr int kMaxLightVisits = 200000;
  while (!open.empty() && visits < kMaxLightVisits) {
    const Node node = open.front();
    open.pop();
    ++visits;
    const LightRgb next_light = Decay(node.light);
    if (EmptyLight(next_light)) {
      continue;
    }
    for (const Vec3i dir : dirs) {
      const Vec3i next{node.cell.x + dir.x, node.cell.y + dir.y,
                       node.cell.z + dir.z};
      if (OccupantAt(next) != nullptr) {
        continue;
      }
      const std::uint64_t key = CellKey(next);
      LightRgb& stored = lights_[key];
      const LightRgb combined = MaxLight(stored, next_light);
      if (combined.r == stored.r && combined.g == stored.g &&
          combined.b == stored.b) {
        continue;
      }
      stored = combined;
      open.push(Node{next, stored});
    }
  }

  bool any = false;
  Aabb bounds{};
  for (const auto& [key, light] : lights_) {
    if (EmptyLight(light)) {
      continue;
    }
    const Vec3i cell{static_cast<int>(key & 0x1fffffu),
                     static_cast<int>((key >> 21) & 0x1fffffu),
                     static_cast<int>((key >> 42) & 0x1fffffu)};
    // Packed keys store the low 21 bits, which is enough for demo coordinates
    // after snapping. Recover signed values from the two's complement window.
    auto unpack = [](std::uint64_t value) {
      int packed = static_cast<int>(value & 0x1fffffu);
      if (packed & 0x100000) {
        packed |= ~0x1fffff;
      }
      return packed;
    };
    IncludePoint(bounds,
                 Vec3i{unpack(key), unpack(key >> 21), unpack(key >> 42)}, any);
    (void)cell;
  }

  light_dirty_ = false;
  Aabb dirty = previous_bounds;
  if (any) {
    dirty = had_light ? Union(previous_bounds, bounds) : bounds;
    light_bounds_ = bounds;
  } else if (had_light) {
    light_bounds_ = {};
  } else {
    return;
  }
  changes_.push_back(WorldChange{ChangeKind::LightUpdated, 0,
                                 Inflate(dirty, kLightStepCells)});
}

LightRgb World::LightAt(Vec3i cell) const {
  const Vec3i snapped = SnapLightCell(cell);
  const auto pack = [](int value) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                      0x1fffffu);
  };
  const std::uint64_t key =
      pack(snapped.x) | (pack(snapped.y) << 21) | (pack(snapped.z) << 42);
  const auto found = lights_.find(key);
  return found == lights_.end() ? LightRgb{} : found->second;
}

std::vector<LightCell> World::LightCells() const {
  std::vector<LightCell> cells;
  cells.reserve(lights_.size());
  auto unpack = [](std::uint64_t value) {
    int packed = static_cast<int>(value & 0x1fffffu);
    if (packed & 0x100000) {
      packed |= ~0x1fffff;
    }
    return packed;
  };
  for (const auto& [key, light] : lights_) {
    cells.push_back(LightCell{
        Vec3i{unpack(key), unpack(key >> 21), unpack(key >> 42)}, light});
  }
  return cells;
}

bool World::SetEmissive(VoxelId id, Emissive emissive) {
  const auto it = voxels_.find(id);
  if (it == voxels_.end()) {
    return false;
  }
  if (emissive.level > kMaxLightLevel) {
    emissive.level = kMaxLightLevel;
  }
  it->second.emissive = emissive;
  light_dirty_ = true;
  return true;
}

}  // namespace glfw_learn::domain
