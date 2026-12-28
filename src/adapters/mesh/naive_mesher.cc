#include "glfw_learn/adapters/mesh/naive_mesher.h"

#include "glfw_learn/adapters/sections/section_index.h"

namespace glfw_learn::adapters {
namespace {

domain::Vec3i FaceNormal(domain::FaceDir face) {
  switch (face) {
    case domain::FaceDir::Front:
      return {0, 0, 1};
    case domain::FaceDir::Back:
      return {0, 0, -1};
    case domain::FaceDir::Top:
      return {0, 1, 0};
    case domain::FaceDir::Bottom:
      return {0, -1, 0};
    case domain::FaceDir::Right:
      return {1, 0, 0};
    case domain::FaceDir::Left:
      return {-1, 0, 0};
  }
  return {};
}

bool FaceCovered(const domain::Voxel& voxel, domain::FaceDir face,
                 const std::vector<domain::Voxel>& snapshot) {
  const domain::Vec3i normal = FaceNormal(face);
  const domain::Aabb bounds = voxel.Bounds();
  const domain::Vec3i probe{
      normal.x > 0 ? bounds.max.x : (normal.x < 0 ? bounds.min.x - 1 : bounds.min.x),
      normal.y > 0 ? bounds.max.y : (normal.y < 0 ? bounds.min.y - 1 : bounds.min.y),
      normal.z > 0 ? bounds.max.z : (normal.z < 0 ? bounds.min.z - 1 : bounds.min.z)};

  for (const domain::Voxel& other : snapshot) {
    if (other.id == voxel.id) {
      continue;
    }
    if (domain::Contains(other.Bounds(), probe) && other.size == voxel.size) {
      return true;
    }
  }
  return false;
}

void EmitFace(application::SectionMesh& mesh, const domain::Voxel& voxel,
              domain::FaceDir face) {
  const domain::FaceProps props = voxel.faces[static_cast<int>(face)];
  float shade = 0.72f;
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
  const float light = props.light / 255.0f * shade;
  const float r = props.r / 255.0f * light;
  const float g = props.g / 255.0f * light;
  const float b = props.b / 255.0f * light;
  const float x0 = static_cast<float>(voxel.origin.x);
  const float y0 = static_cast<float>(voxel.origin.y);
  const float z0 = static_cast<float>(voxel.origin.z);
  const float x1 = static_cast<float>(voxel.origin.x + voxel.size);
  const float y1 = static_cast<float>(voxel.origin.y + voxel.size);
  const float z1 = static_cast<float>(voxel.origin.z + voxel.size);

  application::MeshVertex corners[4]{};
  switch (face) {
    case domain::FaceDir::Front:
      corners[0] = {x0, y0, z1, r, g, b};
      corners[1] = {x1, y0, z1, r, g, b};
      corners[2] = {x1, y1, z1, r, g, b};
      corners[3] = {x0, y1, z1, r, g, b};
      break;
    case domain::FaceDir::Back:
      corners[0] = {x1, y0, z0, r, g, b};
      corners[1] = {x0, y0, z0, r, g, b};
      corners[2] = {x0, y1, z0, r, g, b};
      corners[3] = {x1, y1, z0, r, g, b};
      break;
    case domain::FaceDir::Top:
      corners[0] = {x0, y1, z1, r, g, b};
      corners[1] = {x1, y1, z1, r, g, b};
      corners[2] = {x1, y1, z0, r, g, b};
      corners[3] = {x0, y1, z0, r, g, b};
      break;
    case domain::FaceDir::Bottom:
      corners[0] = {x0, y0, z0, r, g, b};
      corners[1] = {x1, y0, z0, r, g, b};
      corners[2] = {x1, y0, z1, r, g, b};
      corners[3] = {x0, y0, z1, r, g, b};
      break;
    case domain::FaceDir::Right:
      corners[0] = {x1, y0, z1, r, g, b};
      corners[1] = {x1, y0, z0, r, g, b};
      corners[2] = {x1, y1, z0, r, g, b};
      corners[3] = {x1, y1, z1, r, g, b};
      break;
    case domain::FaceDir::Left:
      corners[0] = {x0, y0, z0, r, g, b};
      corners[1] = {x0, y0, z1, r, g, b};
      corners[2] = {x0, y1, z1, r, g, b};
      corners[3] = {x0, y1, z0, r, g, b};
      break;
  }

  const std::uint32_t base =
      static_cast<std::uint32_t>(mesh.vertices.size());
  mesh.vertices.insert(mesh.vertices.end(), std::begin(corners), std::end(corners));
  mesh.indices.insert(mesh.indices.end(),
                      {base, base + 1, base + 2, base, base + 2, base + 3});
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
  for (const domain::Voxel& voxel : snapshot) {
    if (!VoxelStartsInSection(voxel, id)) {
      continue;
    }
    for (int face = 0; face < domain::kFaceCount; ++face) {
      const auto dir = static_cast<domain::FaceDir>(face);
      if (!FaceCovered(voxel, dir, snapshot)) {
        EmitFace(mesh, voxel, dir);
      }
    }
  }
  return mesh;
}

}  // namespace glfw_learn::adapters
