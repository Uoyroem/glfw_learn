#include "glfw_learn/adapters/mesh/naive_mesher.h"

#include "glfw_learn/domain/light_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "glfw_learn/adapters/sections/section_index.h"

namespace glfw_learn::adapters {
namespace {

struct FaceRect {
  int u0 = 0;
  int v0 = 0;
  int u1 = 0;
  int v1 = 0;
};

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

class SnapshotIndex {
 public:
  explicit SnapshotIndex(const std::vector<domain::Voxel>& snapshot)
      : snapshot_(snapshot) {
    for (std::size_t i = 0; i < snapshot_.size(); ++i) {
      const domain::Aabb box = snapshot_[i].Bounds();
      const int min_x = FloorDiv(box.min.x, domain::kOverlapCell);
      const int min_y = FloorDiv(box.min.y, domain::kOverlapCell);
      const int min_z = FloorDiv(box.min.z, domain::kOverlapCell);
      const int max_x = FloorDiv(box.max.x - 1, domain::kOverlapCell);
      const int max_y = FloorDiv(box.max.y - 1, domain::kOverlapCell);
      const int max_z = FloorDiv(box.max.z - 1, domain::kOverlapCell);
      for (int z = min_z; z <= max_z; ++z) {
        for (int y = min_y; y <= max_y; ++y) {
          for (int x = min_x; x <= max_x; ++x) {
            buckets_[CellKey(x, y, z)].push_back(Entry{i, box});
          }
        }
      }
    }
  }

  // Voxels that really overlap the box, without repeats. Sorted by voxel id:
  // the order decides how a face is cut, and the snapshot order may change
  // when an unrelated voxel comes or goes.
  void Collect(const domain::Aabb& box, std::vector<std::size_t>& ids) const {
    ids.clear();
    const int min_x = FloorDiv(box.min.x, domain::kOverlapCell);
    const int min_y = FloorDiv(box.min.y, domain::kOverlapCell);
    const int min_z = FloorDiv(box.min.z, domain::kOverlapCell);
    const int max_x = FloorDiv(box.max.x - 1, domain::kOverlapCell);
    const int max_y = FloorDiv(box.max.y - 1, domain::kOverlapCell);
    const int max_z = FloorDiv(box.max.z - 1, domain::kOverlapCell);
    for (int z = min_z; z <= max_z; ++z) {
      for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
          const auto bucket = buckets_.find(CellKey(x, y, z));
          if (bucket == buckets_.end()) {
            continue;
          }
          for (const Entry& entry : bucket->second) {
            if (domain::Overlaps(entry.bounds, box)) {
              ids.push_back(entry.index);
            }
          }
        }
      }
    }
    std::sort(ids.begin(), ids.end(), [this](std::size_t a, std::size_t b) {
      return snapshot_[a].id < snapshot_[b].id;
    });
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  }

  const domain::Voxel& At(std::size_t index) const { return snapshot_[index]; }

 private:
  // Bounds sit next to the index so a query does not look up every voxel of a
  // crowded cell.
  struct Entry {
    std::size_t index = 0;
    domain::Aabb bounds{};
  };

  const std::vector<domain::Voxel>& snapshot_;
  std::unordered_map<std::uint64_t, std::vector<Entry>> buckets_;
};

domain::Aabb FaceProbeBounds(const domain::Voxel& voxel, domain::FaceDir face) {
  domain::Aabb box = voxel.Bounds();
  switch (face) {
    case domain::FaceDir::Front:
      box.min.z = box.max.z;
      box.max.z += 1;
      break;
    case domain::FaceDir::Back:
      box.max.z = box.min.z;
      box.min.z -= 1;
      break;
    case domain::FaceDir::Top:
      box.min.y = box.max.y;
      box.max.y += 1;
      break;
    case domain::FaceDir::Bottom:
      box.max.y = box.min.y;
      box.min.y -= 1;
      break;
    case domain::FaceDir::Right:
      box.min.x = box.max.x;
      box.max.x += 1;
      break;
    case domain::FaceDir::Left:
      box.max.x = box.min.x;
      box.min.x -= 1;
      break;
  }
  return box;
}

bool Intersect(const FaceRect& a, const FaceRect& b, FaceRect& hit) {
  hit.u0 = std::max(a.u0, b.u0);
  hit.v0 = std::max(a.v0, b.v0);
  hit.u1 = std::min(a.u1, b.u1);
  hit.v1 = std::min(a.v1, b.v1);
  return hit.u0 < hit.u1 && hit.v0 < hit.v1;
}

void Subtract(const FaceRect& src, const FaceRect& cut,
              std::vector<FaceRect>& out) {
  FaceRect hit;
  if (!Intersect(src, cut, hit)) {
    out.push_back(src);
    return;
  }
  if (src.u0 < hit.u0) {
    out.push_back(FaceRect{src.u0, src.v0, hit.u0, src.v1});
  }
  if (hit.u1 < src.u1) {
    out.push_back(FaceRect{hit.u1, src.v0, src.u1, src.v1});
  }
  if (src.v0 < hit.v0) {
    out.push_back(FaceRect{hit.u0, src.v0, hit.u1, hit.v0});
  }
  if (hit.v1 < src.v1) {
    out.push_back(FaceRect{hit.u0, hit.v1, hit.u1, src.v1});
  }
}

FaceRect FaceBounds(const domain::Voxel& voxel, domain::FaceDir face) {
  const domain::Aabb bounds = voxel.Bounds();
  switch (face) {
    case domain::FaceDir::Front:
    case domain::FaceDir::Back:
      return FaceRect{bounds.min.x, bounds.min.y, bounds.max.x, bounds.max.y};
    case domain::FaceDir::Top:
    case domain::FaceDir::Bottom:
      return FaceRect{bounds.min.x, bounds.min.z, bounds.max.x, bounds.max.z};
    case domain::FaceDir::Right:
    case domain::FaceDir::Left:
      return FaceRect{bounds.min.y, bounds.min.z, bounds.max.y, bounds.max.z};
  }
  return {};
}

bool NeighborCover(const domain::Voxel& voxel, domain::FaceDir face,
                   const domain::Voxel& other, FaceRect& covered) {
  const domain::Aabb self = voxel.Bounds();
  const domain::Aabb box = other.Bounds();
  int plane = 0;
  FaceRect projection;
  switch (face) {
    case domain::FaceDir::Front:
      plane = self.max.z;
      if (box.min.z > plane || box.max.z <= plane) {
        return false;
      }
      projection = FaceRect{box.min.x, box.min.y, box.max.x, box.max.y};
      break;
    case domain::FaceDir::Back:
      plane = self.min.z - 1;
      if (box.min.z > plane || box.max.z <= plane) {
        return false;
      }
      projection = FaceRect{box.min.x, box.min.y, box.max.x, box.max.y};
      break;
    case domain::FaceDir::Top:
      plane = self.max.y;
      if (box.min.y > plane || box.max.y <= plane) {
        return false;
      }
      projection = FaceRect{box.min.x, box.min.z, box.max.x, box.max.z};
      break;
    case domain::FaceDir::Bottom:
      plane = self.min.y - 1;
      if (box.min.y > plane || box.max.y <= plane) {
        return false;
      }
      projection = FaceRect{box.min.x, box.min.z, box.max.x, box.max.z};
      break;
    case domain::FaceDir::Right:
      plane = self.max.x;
      if (box.min.x > plane || box.max.x <= plane) {
        return false;
      }
      projection = FaceRect{box.min.y, box.min.z, box.max.y, box.max.z};
      break;
    case domain::FaceDir::Left:
      plane = self.min.x - 1;
      if (box.min.x > plane || box.max.x <= plane) {
        return false;
      }
      projection = FaceRect{box.min.y, box.min.z, box.max.y, box.max.z};
      break;
  }
  return Intersect(FaceBounds(voxel, face), projection, covered);
}

void FaceShade(domain::FaceDir face, float& shade) {
  switch (face) {
    case domain::FaceDir::Top:
      shade = 1.0f;
      break;
    case domain::FaceDir::Bottom:
      shade = 0.45f;
      break;
    case domain::FaceDir::Front:
    case domain::FaceDir::Back:
      shade = 0.78f;
      break;
    case domain::FaceDir::Right:
    case domain::FaceDir::Left:
      shade = 0.62f;
      break;
  }
}

domain::Vec3i FaceLightProbe(const domain::Voxel& voxel, domain::FaceDir face,
                             int u, int v) {
  const domain::Aabb box = voxel.Bounds();
  switch (face) {
    case domain::FaceDir::Front:
      return domain::Vec3i{u, v, box.max.z};
    case domain::FaceDir::Back:
      return domain::Vec3i{u, v, box.min.z - 1};
    case domain::FaceDir::Top:
      return domain::Vec3i{u, box.max.y, v};
    case domain::FaceDir::Bottom:
      return domain::Vec3i{u, box.min.y - 1, v};
    case domain::FaceDir::Right:
      return domain::Vec3i{box.max.x, u, v};
    case domain::FaceDir::Left:
      return domain::Vec3i{box.min.x - 1, u, v};
  }
  return voxel.origin;
}

float Clamp01(float value) { return std::max(0.0f, std::min(1.0f, value)); }

void ApplyEmissive(const domain::Voxel& voxel, float& r, float& g, float& b) {
  if (voxel.emissive.level > 0) {
    const float boost = static_cast<float>(voxel.emissive.level) /
                        static_cast<float>(domain::kMaxLightLevel) * 0.65f;
    r = Clamp01(r + voxel.emissive.r / 255.0f * boost);
    g = Clamp01(g + voxel.emissive.g / 255.0f * boost);
    b = Clamp01(b + voxel.emissive.b / 255.0f * boost);
  }
}

void UnlitColor(const domain::Voxel& voxel, domain::FaceDir face, float& r,
                float& g, float& b) {
  const domain::FaceProps props = voxel.faces[static_cast<int>(face)];
  float shade = 0.72f;
  FaceShade(face, shade);
  r = props.r / 255.0f * shade;
  g = props.g / 255.0f * shade;
  b = props.b / 255.0f * shade;
  ApplyEmissive(voxel, r, g, b);
}

void LitColor(const domain::Voxel& voxel, domain::FaceDir face,
              domain::LightRgb received, float& r, float& g, float& b) {
  const domain::FaceProps props = voxel.faces[static_cast<int>(face)];
  float shade = 0.72f;
  FaceShade(face, shade);
  const float ambient = static_cast<float>(domain::kAmbientIntensity);
  const float scale = 1.0f / static_cast<float>(domain::kLightMax);
  r = props.r / 255.0f * shade * Clamp01(ambient + received.r * scale);
  g = props.g / 255.0f * shade * Clamp01(ambient + received.g * scale);
  b = props.b / 255.0f * shade * Clamp01(ambient + received.b * scale);
  ApplyEmissive(voxel, r, g, b);
}

bool SameLight(domain::LightRgb a, domain::LightRgb b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

struct CornerColor {
  float r = 1;
  float g = 1;
  float b = 1;
};

void EmitQuad(application::SectionMesh& mesh, const domain::Voxel& voxel,
              domain::FaceDir face, int u0, int v0, int u1, int v1,
              const CornerColor corners_rgb[4]) {
  const float x0 = static_cast<float>(voxel.origin.x);
  const float y0 = static_cast<float>(voxel.origin.y);
  const float z0 = static_cast<float>(voxel.origin.z);
  const int extent = voxel.Extent();
  const float x1 = static_cast<float>(voxel.origin.x + extent);
  const float y1 = static_cast<float>(voxel.origin.y + extent);
  const float fu0 = static_cast<float>(u0);
  const float fv0 = static_cast<float>(v0);
  const float fu1 = static_cast<float>(u1);
  const float fv1 = static_cast<float>(v1);

  application::MeshVertex corners[4]{};
  switch (face) {
    case domain::FaceDir::Front:
      corners[0] = {fu0, fv0, static_cast<float>(voxel.origin.z + extent),
                    corners_rgb[0].r, corners_rgb[0].g, corners_rgb[0].b};
      corners[1] = {fu1, fv0, static_cast<float>(voxel.origin.z + extent),
                    corners_rgb[1].r, corners_rgb[1].g, corners_rgb[1].b};
      corners[2] = {fu1, fv1, static_cast<float>(voxel.origin.z + extent),
                    corners_rgb[2].r, corners_rgb[2].g, corners_rgb[2].b};
      corners[3] = {fu0, fv1, static_cast<float>(voxel.origin.z + extent),
                    corners_rgb[3].r, corners_rgb[3].g, corners_rgb[3].b};
      break;
    case domain::FaceDir::Back:
      corners[0] = {fu1, fv0, z0, corners_rgb[1].r, corners_rgb[1].g,
                    corners_rgb[1].b};
      corners[1] = {fu0, fv0, z0, corners_rgb[0].r, corners_rgb[0].g,
                    corners_rgb[0].b};
      corners[2] = {fu0, fv1, z0, corners_rgb[3].r, corners_rgb[3].g,
                    corners_rgb[3].b};
      corners[3] = {fu1, fv1, z0, corners_rgb[2].r, corners_rgb[2].g,
                    corners_rgb[2].b};
      break;
    case domain::FaceDir::Top:
      corners[0] = {fu0, y1, fv1, corners_rgb[3].r, corners_rgb[3].g,
                    corners_rgb[3].b};
      corners[1] = {fu1, y1, fv1, corners_rgb[2].r, corners_rgb[2].g,
                    corners_rgb[2].b};
      corners[2] = {fu1, y1, fv0, corners_rgb[1].r, corners_rgb[1].g,
                    corners_rgb[1].b};
      corners[3] = {fu0, y1, fv0, corners_rgb[0].r, corners_rgb[0].g,
                    corners_rgb[0].b};
      break;
    case domain::FaceDir::Bottom:
      corners[0] = {fu0, y0, fv0, corners_rgb[0].r, corners_rgb[0].g,
                    corners_rgb[0].b};
      corners[1] = {fu1, y0, fv0, corners_rgb[1].r, corners_rgb[1].g,
                    corners_rgb[1].b};
      corners[2] = {fu1, y0, fv1, corners_rgb[2].r, corners_rgb[2].g,
                    corners_rgb[2].b};
      corners[3] = {fu0, y0, fv1, corners_rgb[3].r, corners_rgb[3].g,
                    corners_rgb[3].b};
      break;
    case domain::FaceDir::Right:
      corners[0] = {x1, fu0, fv1, corners_rgb[3].r, corners_rgb[3].g,
                    corners_rgb[3].b};
      corners[1] = {x1, fu0, fv0, corners_rgb[0].r, corners_rgb[0].g,
                    corners_rgb[0].b};
      corners[2] = {x1, fu1, fv0, corners_rgb[1].r, corners_rgb[1].g,
                    corners_rgb[1].b};
      corners[3] = {x1, fu1, fv1, corners_rgb[2].r, corners_rgb[2].g,
                    corners_rgb[2].b};
      break;
    case domain::FaceDir::Left:
      corners[0] = {x0, fu0, fv0, corners_rgb[0].r, corners_rgb[0].g,
                    corners_rgb[0].b};
      corners[1] = {x0, fu0, fv1, corners_rgb[3].r, corners_rgb[3].g,
                    corners_rgb[3].b};
      corners[2] = {x0, fu1, fv1, corners_rgb[2].r, corners_rgb[2].g,
                    corners_rgb[2].b};
      corners[3] = {x0, fu1, fv0, corners_rgb[1].r, corners_rgb[1].g,
                    corners_rgb[1].b};
      break;
  }

  const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
  mesh.vertices.insert(mesh.vertices.end(), std::begin(corners),
                       std::end(corners));
  mesh.indices.insert(mesh.indices.end(),
                      {base, base + 1, base + 2, base, base + 2, base + 3});
}

int CornerCoord(int lo, int hi, bool far_edge) {
  if (!far_edge) {
    return lo;
  }
  return std::max(lo, hi - 1);
}

void SampleCorner(const domain::Voxel& voxel, domain::FaceDir face,
                  domain::LightRgb light, CornerColor& color) {
  LitColor(voxel, face, light, color.r, color.g, color.b);
}

void EmitUnlitRect(application::SectionMesh& mesh, const domain::Voxel& voxel,
                   domain::FaceDir face, const FaceRect& rect) {
  CornerColor color;
  UnlitColor(voxel, face, color.r, color.g, color.b);
  const CornerColor corners[4] = {color, color, color, color};
  EmitQuad(mesh, voxel, face, rect.u0, rect.v0, rect.u1, rect.v1, corners);
}

void EmitLitRect(application::SectionMesh& mesh, const domain::Voxel& voxel,
                 domain::FaceDir face, const FaceRect& rect,
                 domain::LightSampleCache& lights, int depth, int quality) {
  const int u_lo = CornerCoord(rect.u0, rect.u1, false);
  const int u_hi = CornerCoord(rect.u0, rect.u1, true);
  const int v_lo = CornerCoord(rect.v0, rect.v1, false);
  const int v_hi = CornerCoord(rect.v0, rect.v1, true);
  const domain::LightRgb light00 =
      lights.At(FaceLightProbe(voxel, face, u_lo, v_lo));
  const domain::LightRgb light10 =
      lights.At(FaceLightProbe(voxel, face, u_hi, v_lo));
  const domain::LightRgb light11 =
      lights.At(FaceLightProbe(voxel, face, u_hi, v_hi));
  const domain::LightRgb light01 =
      lights.At(FaceLightProbe(voxel, face, u_lo, v_hi));
  const bool uniform = SameLight(light00, light10) &&
                       SameLight(light00, light11) &&
                       SameLight(light00, light01);
  const int width = rect.u1 - rect.u0;
  const int height = rect.v1 - rect.v0;
  int max_depth = 0;
  for (int span = 1; span < quality; span *= 2) {
    ++max_depth;
  }
  if (uniform || width <= 1 || height <= 1 || depth >= max_depth) {
    CornerColor corners[4]{};
    SampleCorner(voxel, face, light00, corners[0]);
    SampleCorner(voxel, face, light10, corners[1]);
    SampleCorner(voxel, face, light11, corners[2]);
    SampleCorner(voxel, face, light01, corners[3]);
    EmitQuad(mesh, voxel, face, rect.u0, rect.v0, rect.u1, rect.v1, corners);
    return;
  }

  const int mid_u = rect.u0 + width / 2;
  const int mid_v = rect.v0 + height / 2;
  EmitLitRect(mesh, voxel, face, FaceRect{rect.u0, rect.v0, mid_u, mid_v},
              lights, depth + 1, quality);
  EmitLitRect(mesh, voxel, face, FaceRect{mid_u, rect.v0, rect.u1, mid_v},
              lights, depth + 1, quality);
  EmitLitRect(mesh, voxel, face, FaceRect{mid_u, mid_v, rect.u1, rect.v1},
              lights, depth + 1, quality);
  EmitLitRect(mesh, voxel, face, FaceRect{rect.u0, mid_v, mid_u, rect.v1},
              lights, depth + 1, quality);
}

void EmitVisibleFace(application::SectionMesh& mesh, const domain::Voxel& voxel,
                     domain::FaceDir face, const SnapshotIndex& index,
                     domain::LightSampleCache& lights, bool lighting_grid,
                     int quality) {
  std::vector<FaceRect> visible{FaceBounds(voxel, face)};
  std::vector<std::size_t> candidates;
  index.Collect(FaceProbeBounds(voxel, face), candidates);
  for (const std::size_t candidate : candidates) {
    const domain::Voxel& other = index.At(candidate);
    if (other.id == voxel.id) {
      continue;
    }
    FaceRect covered;
    if (!NeighborCover(voxel, face, other, covered)) {
      continue;
    }
    std::vector<FaceRect> next;
    next.reserve(visible.size() + 3);
    for (const FaceRect& rect : visible) {
      Subtract(rect, covered, next);
    }
    visible.swap(next);
    if (visible.empty()) {
      return;
    }
  }

  for (const FaceRect& rect : visible) {
    if (lighting_grid) {
      EmitLitRect(mesh, voxel, face, rect, lights, 0, quality);
    } else {
      EmitUnlitRect(mesh, voxel, face, rect);
    }
  }
}

bool VoxelStartsInSection(const domain::Voxel& voxel,
                          application::SectionId id) {
  return SectionOf(voxel.origin) == id;
}

bool SameVoxel(const domain::Voxel& a, const domain::Voxel& b) {
  for (int face = 0; face < domain::kFaceCount; ++face) {
    const domain::FaceProps& left = a.faces[face];
    const domain::FaceProps& right = b.faces[face];
    if (left.r != right.r || left.g != right.g || left.b != right.b ||
        left.a != right.a || left.light != right.light) {
      return false;
    }
  }
  return a.id == b.id && a.origin.x == b.origin.x && a.origin.y == b.origin.y &&
         a.origin.z == b.origin.z && a.size == b.size &&
         domain::SameEmissive(a.emissive, b.emissive);
}

}  // namespace

void NaiveMesher::ApplyLightingEpoch() {
  const std::uint64_t epoch = lighting_epoch_.load();
  if (epoch == applied_lighting_epoch_) {
    return;
  }
  cache_.Clear();
  sections_.clear();
  prepared_full_snapshot_ = false;
  applied_lighting_epoch_ = epoch;
}

void NaiveMesher::SetLighting(bool lighting_grid, int quality) {
  if (quality != 4 && quality != 8 && quality != 16) {
    quality = domain::kMaxLightSamplesPerFace;
  }
  const bool same = lighting_grid_.load() == lighting_grid &&
                    light_quality_.load() == quality;
  lighting_grid_.store(lighting_grid);
  light_quality_.store(quality);
  if (!same) {
    lighting_epoch_.fetch_add(1);
  }
}

void NaiveMesher::PrepareSnapshot(const std::vector<domain::Voxel>& voxels,
                                  std::uint64_t generation) {
  ApplyLightingEpoch();
  if (!lighting_grid_.load()) {
    prepared_full_snapshot_ = false;
    prepared_generation_ = generation;
    return;
  }
  cache_.Sync(voxels, generation);
  prepared_full_snapshot_ = true;
  prepared_generation_ = generation;
}

void NaiveMesher::StartSamplePool() { cache_.StartPool(); }

void NaiveMesher::StopSamplePool() { cache_.StopPool(); }

void NaiveMesher::SetCacheReadOnly(bool read_only) {
  cache_.SetReadOnly(read_only);
}

application::SectionMesh NaiveMesher::Build(
    application::SectionId id, const std::vector<domain::Voxel>& snapshot,
    std::uint64_t generation) {
  ApplyLightingEpoch();
  const bool lighting_grid = lighting_grid_.load();
  const int quality = light_quality_.load();
  if (lighting_grid &&
      (!prepared_full_snapshot_ || prepared_generation_ != generation)) {
    cache_.Sync(snapshot, generation);
    prepared_full_snapshot_ = false;
    prepared_generation_ = generation;
  }
  if (lighting_grid && !cache_.ReadOnly()) {
    return BuildLit(id, snapshot, quality);
  }
  application::SectionMesh mesh;
  const SnapshotIndex index(snapshot);
  for (const domain::Voxel& voxel : snapshot) {
    if (!VoxelStartsInSection(voxel, id)) {
      continue;
    }
    for (int face = 0; face < domain::kFaceCount; ++face) {
      EmitVisibleFace(mesh, voxel, static_cast<domain::FaceDir>(face), index,
                      cache_, lighting_grid, quality);
    }
  }
  return mesh;
}

// Same mesh as building every face anew. A face is reused while its voxel is
// the same and neither occupancy nor light changed next to it.
application::SectionMesh NaiveMesher::BuildLit(
    application::SectionId id, const std::vector<domain::Voxel>& snapshot,
    int quality) {
  ++build_;
  SectionFaces& known = sections_[id];
  std::optional<SnapshotIndex> index;
  application::SectionMesh scratch;
  std::vector<const VoxelMesh*> order;
  std::size_t vertex_count = 0;
  for (const domain::Voxel& voxel : snapshot) {
    if (!VoxelStartsInSection(voxel, id)) {
      continue;
    }
    const auto [found, created] = known.try_emplace(voxel.id);
    VoxelMesh& entry = found->second;
    const bool same_voxel = !created && SameVoxel(entry.voxel, voxel);
    for (int face = 0; face < domain::kFaceCount; ++face) {
      const auto dir = static_cast<domain::FaceDir>(face);
      FaceMesh& kept = entry.faces[static_cast<std::size_t>(face)];
      if (!same_voxel ||
          cache_.ChangedSince(FaceProbeBounds(voxel, dir), entry.serial)) {
        if (!index) {
          index.emplace(snapshot);
        }
        scratch.vertices.clear();
        scratch.indices.clear();
        cache_.BeginSamples();
        EmitVisibleFace(scratch, voxel, dir, *index, cache_, true, quality);
        std::vector<std::uint64_t> cells = cache_.EndSamples();
        // Released after the new samples are retained, so shared cells stay.
        cache_.Release(kept.cells);
        kept.cells = std::move(cells);
        kept.vertices.assign(scratch.vertices.begin(), scratch.vertices.end());
      }
      vertex_count += kept.vertices.size();
    }
    entry.voxel = voxel;
    entry.serial = cache_.Serial();
    entry.build = build_;
    order.push_back(&entry);
  }

  application::SectionMesh mesh;
  mesh.vertices.reserve(vertex_count);
  for (const VoxelMesh* entry : order) {
    for (const FaceMesh& face : entry->faces) {
      mesh.vertices.insert(mesh.vertices.end(), face.vertices.begin(),
                           face.vertices.end());
    }
  }
  mesh.indices.resize(vertex_count / 4 * 6);
  std::uint32_t* out = mesh.indices.data();
  for (std::uint32_t base = 0; base < vertex_count; base += 4) {
    for (const std::uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
      *out++ = base + corner;
    }
  }

  for (auto it = known.begin(); it != known.end();) {
    if (it->second.build == build_) {
      ++it;
      continue;
    }
    for (const FaceMesh& face : it->second.faces) {
      cache_.Release(face.cells);
    }
    it = known.erase(it);
  }
  if (known.empty()) {
    sections_.erase(id);
  }
  return mesh;
}

}  // namespace glfw_learn::adapters
