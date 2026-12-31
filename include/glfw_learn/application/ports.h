#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "glfw_learn/domain/types.h"
#include "glfw_learn/domain/world.h"

namespace glfw_learn::application {

struct SectionId {
  int x = 0;
  int y = 0;
  int z = 0;

  bool operator==(const SectionId& other) const {
    return x == other.x && y == other.y && z == other.z;
  }

  bool operator<(const SectionId& other) const {
    if (x != other.x) {
      return x < other.x;
    }
    if (y != other.y) {
      return y < other.y;
    }
    return z < other.z;
  }
};

struct SectionIdHash {
  std::size_t operator()(const SectionId& id) const {
    return (static_cast<std::size_t>(id.x) * 73856093u) ^
           (static_cast<std::size_t>(id.y) * 19349663u) ^
           (static_cast<std::size_t>(id.z) * 83492791u);
  }
};

struct MeshVertex {
  float x = 0;
  float y = 0;
  float z = 0;
  float r = 1;
  float g = 1;
  float b = 1;
};

struct SectionMesh {
  std::vector<MeshVertex> vertices;
  std::vector<std::uint32_t> indices;
};

struct Mat4 {
  float m[16]{};
};

struct HudRect {
  float x = 0;
  float y = 0;
  float w = 0;
  float h = 0;
  float r = 1;
  float g = 1;
  float b = 1;
  float a = 1;
};

class IWorldStore {
 public:
  virtual ~IWorldStore() = default;
  virtual domain::World& GetWorld() = 0;
  virtual const domain::World& GetWorld() const = 0;
  virtual std::vector<domain::WorldChange> DrainChanges() = 0;
};

class ISectionIndex {
 public:
  virtual ~ISectionIndex() = default;
  virtual std::vector<SectionId> DirtySections(
      const std::vector<domain::WorldChange>& changes) const = 0;
  virtual domain::Aabb SnapshotBounds(SectionId id) const = 0;
  virtual SectionId SectionOf(domain::Vec3i point) const = 0;
};

class IMesher {
 public:
  virtual ~IMesher() = default;
  virtual void PrepareSnapshot(const std::vector<domain::Voxel>& voxels,
                               std::uint64_t generation) {
    (void)voxels;
    (void)generation;
  }
  virtual void StartSamplePool() {}
  virtual void StopSamplePool() {}
  virtual void SetCacheReadOnly(bool read_only) { (void)read_only; }
  virtual void SetLighting(bool lighting_grid, int quality) {
    (void)lighting_grid;
    (void)quality;
  }
  virtual SectionMesh Build(SectionId id,
                            const std::vector<domain::Voxel>& snapshot,
                            std::uint64_t generation = 0) = 0;
};

class IGpuCache {
 public:
  virtual ~IGpuCache() = default;
  virtual void Upload(SectionId id, const SectionMesh& mesh) = 0;
};

class IRenderer {
 public:
  virtual ~IRenderer() = default;
  virtual bool BeginFrame() = 0;
  virtual void Draw(const Mat4& view_projection) = 0;
  virtual void DrawOverlay(const std::vector<HudRect>& rects) { (void)rects; }
  virtual void EndFrame() = 0;
};

}  // namespace glfw_learn::application
