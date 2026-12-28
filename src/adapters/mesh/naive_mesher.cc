#include "glfw_learn/adapters/mesh/naive_mesher.h"

#include <algorithm>
#include <vector>

#include "glfw_learn/adapters/sections/section_index.h"

namespace glfw_learn::adapters {
namespace {

int CoverageStep(const std::vector<domain::Voxel>& snapshot) {
  int step = domain::kGridResolution;
  for (const domain::Voxel& voxel : snapshot) {
    step = std::min(step, voxel.Extent());
  }
  return std::max(1, step);
}

domain::Vec3i FaceProbe(const domain::Voxel& voxel, domain::FaceDir face, int u,
                        int v) {
  const domain::Aabb bounds = voxel.Bounds();
  switch (face) {
    case domain::FaceDir::Front:
      return {u, v, bounds.max.z};
    case domain::FaceDir::Back:
      return {u, v, bounds.min.z - 1};
    case domain::FaceDir::Top:
      return {u, bounds.max.y, v};
    case domain::FaceDir::Bottom:
      return {u, bounds.min.y - 1, v};
    case domain::FaceDir::Right:
      return {bounds.max.x, u, v};
    case domain::FaceDir::Left:
      return {bounds.min.x - 1, u, v};
  }
  return {};
}

void FaceAxes(const domain::Voxel& voxel, domain::FaceDir face, int& u0, int& v0) {
  switch (face) {
    case domain::FaceDir::Front:
    case domain::FaceDir::Back:
      u0 = voxel.origin.x;
      v0 = voxel.origin.y;
      break;
    case domain::FaceDir::Top:
    case domain::FaceDir::Bottom:
      u0 = voxel.origin.x;
      v0 = voxel.origin.z;
      break;
    case domain::FaceDir::Right:
    case domain::FaceDir::Left:
      u0 = voxel.origin.y;
      v0 = voxel.origin.z;
      break;
  }
}

bool CellCovered(const domain::Voxel& voxel, domain::FaceDir face, int u, int v,
                 const std::vector<domain::Voxel>& snapshot) {
  const domain::Vec3i probe = FaceProbe(voxel, face, u, v);
  for (const domain::Voxel& other : snapshot) {
    if (other.id != voxel.id && domain::Contains(other.Bounds(), probe)) {
      return true;
    }
  }
  return false;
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

void EmitQuad(application::SectionMesh& mesh, const domain::Voxel& voxel,
              domain::FaceDir face, int u0, int v0, int u1, int v1) {
  const domain::FaceProps props = voxel.faces[static_cast<int>(face)];
  float shade = 0.72f;
  FaceShade(face, shade);
  const float light = props.light / 255.0f * shade;
  const float r = props.r / 255.0f * light;
  const float g = props.g / 255.0f * light;
  const float b = props.b / 255.0f * light;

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
      corners[0] = {fu0, fv0, static_cast<float>(voxel.origin.z + extent), r, g, b};
      corners[1] = {fu1, fv0, static_cast<float>(voxel.origin.z + extent), r, g, b};
      corners[2] = {fu1, fv1, static_cast<float>(voxel.origin.z + extent), r, g, b};
      corners[3] = {fu0, fv1, static_cast<float>(voxel.origin.z + extent), r, g, b};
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
  mesh.vertices.insert(mesh.vertices.end(), std::begin(corners), std::end(corners));
  mesh.indices.insert(mesh.indices.end(),
                      {base, base + 1, base + 2, base, base + 2, base + 3});
}

void EmitVisibleFace(application::SectionMesh& mesh, const domain::Voxel& voxel,
                     domain::FaceDir face,
                     const std::vector<domain::Voxel>& snapshot,
                     int coverage_step) {
  int u0 = 0;
  int v0 = 0;
  FaceAxes(voxel, face, u0, v0);
  const int cells = std::max(1, voxel.Extent() / coverage_step);
  std::vector<char> covered(static_cast<std::size_t>(cells * cells), 0);

  for (int v = 0; v < cells; ++v) {
    for (int u = 0; u < cells; ++u) {
      covered[static_cast<std::size_t>(v * cells + u)] = static_cast<char>(
          CellCovered(voxel, face, u0 + u * coverage_step, v0 + v * coverage_step,
                      snapshot));
    }
  }

  std::vector<char> used(covered.size(), 0);
  for (int v = 0; v < cells; ++v) {
    for (int u = 0; u < cells; ++u) {
      const std::size_t index = static_cast<std::size_t>(v * cells + u);
      if (covered[index] || used[index]) {
        continue;
      }

      int width = 1;
      while (u + width < cells &&
             !covered[static_cast<std::size_t>(v * cells + u + width)] &&
             !used[static_cast<std::size_t>(v * cells + u + width)]) {
        ++width;
      }

      int height = 1;
      bool can_grow = true;
      while (can_grow && v + height < cells) {
        for (int du = 0; du < width; ++du) {
          const std::size_t next =
              static_cast<std::size_t>((v + height) * cells + u + du);
          if (covered[next] || used[next]) {
            can_grow = false;
            break;
          }
        }
        if (can_grow) {
          ++height;
        }
      }

      for (int dv = 0; dv < height; ++dv) {
        for (int du = 0; du < width; ++du) {
          used[static_cast<std::size_t>((v + dv) * cells + u + du)] = 1;
        }
      }

      EmitQuad(mesh, voxel, face, u0 + u * coverage_step, v0 + v * coverage_step,
               u0 + (u + width) * coverage_step,
               v0 + (v + height) * coverage_step);
    }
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
  application::SectionMesh mesh;
  const int coverage_step = CoverageStep(snapshot);
  for (const domain::Voxel& voxel : snapshot) {
    if (!VoxelStartsInSection(voxel, id)) {
      continue;
    }
    for (int face = 0; face < domain::kFaceCount; ++face) {
      EmitVisibleFace(mesh, voxel, static_cast<domain::FaceDir>(face), snapshot,
                      coverage_step);
    }
  }
  return mesh;
}

}  // namespace glfw_learn::adapters
