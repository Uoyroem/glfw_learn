#include "glfw_learn/adapters/mesh/naive_mesher.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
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
            buckets_[CellKey(x, y, z)].push_back(i);
          }
        }
      }
    }
  }

  void Collect(const domain::Aabb& box, std::vector<std::size_t>& ids) const {
    ids.clear();
    const int min_x = FloorDiv(box.min.x, domain::kOverlapCell);
    const int min_y = FloorDiv(box.min.y, domain::kOverlapCell);
    const int min_z = FloorDiv(box.min.z, domain::kOverlapCell);
    const int max_x = FloorDiv(box.max.x - 1, domain::kOverlapCell);
    const int max_y = FloorDiv(box.max.y - 1, domain::kOverlapCell);
    const int max_z = FloorDiv(box.max.z - 1, domain::kOverlapCell);
    std::unordered_set<std::size_t> unique;
    for (int z = min_z; z <= max_z; ++z) {
      for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
          const auto bucket = buckets_.find(CellKey(x, y, z));
          if (bucket == buckets_.end()) {
            continue;
          }
          for (const std::size_t id : bucket->second) {
            unique.insert(id);
          }
        }
      }
    }
    ids.assign(unique.begin(), unique.end());
  }

  const domain::Voxel& At(std::size_t index) const { return snapshot_[index]; }

 private:
  const std::vector<domain::Voxel>& snapshot_;
  std::unordered_map<std::uint64_t, std::vector<std::size_t>> buckets_;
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

class LightIndex {
 public:
  explicit LightIndex(const std::vector<domain::LightCell>& lights) {
    for (const domain::LightCell& cell : lights) {
      lights_[Key(cell.cell)] = cell.light;
    }
  }

  domain::LightRgb At(domain::Vec3i cell) const {
    const auto found = lights_.find(Key(domain::SnapLightCell(cell)));
    return found == lights_.end() ? domain::LightRgb{} : found->second;
  }

 private:
  static std::uint64_t Key(domain::Vec3i cell) {
    const auto pack = [](int value) {
      return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value) &
                                        0x1fffffu);
    };
    return pack(cell.x) | (pack(cell.y) << 21) | (pack(cell.z) << 42);
  }

  std::unordered_map<std::uint64_t, domain::LightRgb> lights_;
};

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

void LitColor(const domain::Voxel& voxel, domain::FaceDir face,
              domain::LightRgb received, float& r, float& g, float& b) {
  const domain::FaceProps props = voxel.faces[static_cast<int>(face)];
  float shade = 0.72f;
  FaceShade(face, shade);
  const float scale = 1.0f / static_cast<float>(domain::kMaxLightLevel);
  r = props.r / 255.0f * shade *
      Clamp01((domain::kAmbientLight + received.r) * scale);
  g = props.g / 255.0f * shade *
      Clamp01((domain::kAmbientLight + received.g) * scale);
  b = props.b / 255.0f * shade *
      Clamp01((domain::kAmbientLight + received.b) * scale);
  if (voxel.emissive.level > 0) {
    const float boost =
        static_cast<float>(voxel.emissive.level) * scale * 0.65f;
    r = Clamp01(r + voxel.emissive.r / 255.0f * boost);
    g = Clamp01(g + voxel.emissive.g / 255.0f * boost);
    b = Clamp01(b + voxel.emissive.b / 255.0f * boost);
  }
}

bool SameLight(domain::LightRgb a, domain::LightRgb b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

void EmitQuad(application::SectionMesh& mesh, const domain::Voxel& voxel,
              domain::FaceDir face, int u0, int v0, int u1, int v1, float r,
              float g, float b) {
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
                    r,   g,   b};
      corners[1] = {fu1, fv0, static_cast<float>(voxel.origin.z + extent),
                    r,   g,   b};
      corners[2] = {fu1, fv1, static_cast<float>(voxel.origin.z + extent),
                    r,   g,   b};
      corners[3] = {fu0, fv1, static_cast<float>(voxel.origin.z + extent),
                    r,   g,   b};
      break;
    case domain::FaceDir::Back:
      corners[0] = {fu1, fv0, z0, r, g, b};
      corners[1] = {fu0, fv0, z0, r, g, b};
      corners[2] = {fu0, fv1, z0, r, g, b};
      corners[3] = {fu1, fv1, z0, r, g, b};
      break;
    case domain::FaceDir::Top:
      corners[0] = {fu0, y1, fv1, r, g, b};
      corners[1] = {fu1, y1, fv1, r, g, b};
      corners[2] = {fu1, y1, fv0, r, g, b};
      corners[3] = {fu0, y1, fv0, r, g, b};
      break;
    case domain::FaceDir::Bottom:
      corners[0] = {fu0, y0, fv0, r, g, b};
      corners[1] = {fu1, y0, fv0, r, g, b};
      corners[2] = {fu1, y0, fv1, r, g, b};
      corners[3] = {fu0, y0, fv1, r, g, b};
      break;
    case domain::FaceDir::Right:
      corners[0] = {x1, fu0, fv1, r, g, b};
      corners[1] = {x1, fu0, fv0, r, g, b};
      corners[2] = {x1, fu1, fv0, r, g, b};
      corners[3] = {x1, fu1, fv1, r, g, b};
      break;
    case domain::FaceDir::Left:
      corners[0] = {x0, fu0, fv0, r, g, b};
      corners[1] = {x0, fu0, fv1, r, g, b};
      corners[2] = {x0, fu1, fv1, r, g, b};
      corners[3] = {x0, fu1, fv0, r, g, b};
      break;
  }

  const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
  mesh.vertices.insert(mesh.vertices.end(), std::begin(corners),
                       std::end(corners));
  mesh.indices.insert(mesh.indices.end(),
                      {base, base + 1, base + 2, base, base + 2, base + 3});
}

void EmitLitRect(application::SectionMesh& mesh, const domain::Voxel& voxel,
                 domain::FaceDir face, const FaceRect& rect,
                 const LightIndex& lights) {
  const int width = std::max(1, rect.u1 - rect.u0);
  const int height = std::max(1, rect.v1 - rect.v0);
  int steps_u = std::max(
      1, (width + domain::kLightStepCells - 1) / domain::kLightStepCells);
  int steps_v = std::max(
      1, (height + domain::kLightStepCells - 1) / domain::kLightStepCells);
  steps_u = std::min(steps_u, domain::kMaxLightSamplesPerFace);
  steps_v = std::min(steps_v, domain::kMaxLightSamplesPerFace);

  std::vector<domain::LightRgb> samples;
  samples.reserve(static_cast<std::size_t>(steps_u * steps_v));
  bool uniform = true;
  domain::LightRgb first{};
  for (int v = 0; v < steps_v; ++v) {
    for (int u = 0; u < steps_u; ++u) {
      const int su = rect.u0 + (u * width) / steps_u + width / (steps_u * 2);
      const int sv = rect.v0 + (v * height) / steps_v + height / (steps_v * 2);
      const domain::LightRgb sample =
          lights.At(FaceLightProbe(voxel, face, su, sv));
      if (samples.empty()) {
        first = sample;
      } else if (!SameLight(first, sample)) {
        uniform = false;
      }
      samples.push_back(sample);
    }
  }

  if (uniform || steps_u * steps_v == 1) {
    float r = 1;
    float g = 1;
    float b = 1;
    LitColor(voxel, face, first, r, g, b);
    EmitQuad(mesh, voxel, face, rect.u0, rect.v0, rect.u1, rect.v1, r, g, b);
    return;
  }

  for (int v = 0; v < steps_v; ++v) {
    for (int u = 0; u < steps_u; ++u) {
      const int u0 = rect.u0 + (u * width) / steps_u;
      const int v0 = rect.v0 + (v * height) / steps_v;
      const int u1 = rect.u0 + ((u + 1) * width) / steps_u;
      const int v1 = rect.v0 + ((v + 1) * height) / steps_v;
      float r = 1;
      float g = 1;
      float b = 1;
      LitColor(voxel, face, samples[static_cast<std::size_t>(v * steps_u + u)],
               r, g, b);
      EmitQuad(mesh, voxel, face, u0, v0, std::max(u0 + 1, u1),
               std::max(v0 + 1, v1), r, g, b);
    }
  }
}

void EmitVisibleFace(application::SectionMesh& mesh, const domain::Voxel& voxel,
                     domain::FaceDir face, const SnapshotIndex& index,
                     const LightIndex& lights) {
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
    EmitLitRect(mesh, voxel, face, rect, lights);
  }
}

bool VoxelStartsInSection(const domain::Voxel& voxel,
                          application::SectionId id) {
  return SectionOf(voxel.origin) == id;
}

}  // namespace

application::SectionMesh NaiveMesher::Build(
    application::SectionId id,
    const std::vector<domain::Voxel>& snapshot) const {
  return Build(id, snapshot, {});
}

application::SectionMesh NaiveMesher::Build(
    application::SectionId id, const std::vector<domain::Voxel>& snapshot,
    const std::vector<domain::LightCell>& lights) const {
  application::SectionMesh mesh;
  const SnapshotIndex index(snapshot);
  const LightIndex light_index(lights);
  for (const domain::Voxel& voxel : snapshot) {
    if (!VoxelStartsInSection(voxel, id)) {
      continue;
    }
    for (int face = 0; face < domain::kFaceCount; ++face) {
      EmitVisibleFace(mesh, voxel, static_cast<domain::FaceDir>(face), index,
                      light_index);
    }
  }
  return mesh;
}

}  // namespace glfw_learn::adapters
