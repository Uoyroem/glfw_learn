#include "glfw_learn/adapters/sections/section_index.h"

#include <algorithm>
#include <unordered_set>

namespace glfw_learn::adapters {
namespace {

int FloorDiv(int value, int divisor) {
  if (value >= 0) {
    return value / divisor;
  }
  return -(((-value) + divisor - 1) / divisor);
}

struct SectionIdHash {
  std::size_t operator()(const application::SectionId& id) const {
    return (static_cast<std::size_t>(id.x) * 73856093u) ^
           (static_cast<std::size_t>(id.y) * 19349663u) ^
           (static_cast<std::size_t>(id.z) * 83492791u);
  }
};

}  // namespace

application::SectionId SectionOf(domain::Vec3i point) {
  return application::SectionId{FloorDiv(point.x, kSectionSize),
                                FloorDiv(point.y, kSectionSize),
                                FloorDiv(point.z, kSectionSize)};
}

domain::Aabb SectionBounds(application::SectionId id) {
  const domain::Vec3i min{id.x * kSectionSize, id.y * kSectionSize,
                          id.z * kSectionSize};
  return domain::Aabb{
      min, domain::Vec3i{min.x + kSectionSize, min.y + kSectionSize,
                         min.z + kSectionSize}};
}

std::vector<application::SectionId> SectionIndex::DirtySections(
    const std::vector<domain::WorldChange>& changes) const {
  std::unordered_set<application::SectionId, SectionIdHash> unique;
  for (const domain::WorldChange& change : changes) {
    domain::Aabb bounds = change.bounds;
    bounds.min.x -= 1;
    bounds.min.y -= 1;
    bounds.min.z -= 1;
    bounds.max.x += 1;
    bounds.max.y += 1;
    bounds.max.z += 1;

    const application::SectionId min_id = SectionOf(bounds.min);
    const application::SectionId max_id =
        SectionOf(domain::Vec3i{bounds.max.x - 1, bounds.max.y - 1,
                                bounds.max.z - 1});
    for (int z = min_id.z; z <= max_id.z; ++z) {
      for (int y = min_id.y; y <= max_id.y; ++y) {
        for (int x = min_id.x; x <= max_id.x; ++x) {
          unique.insert(application::SectionId{x, y, z});
        }
      }
    }
  }

  std::vector<application::SectionId> dirty(unique.begin(), unique.end());
  std::sort(dirty.begin(), dirty.end(),
            [](const application::SectionId& a, const application::SectionId& b) {
              if (a.x != b.x) return a.x < b.x;
              if (a.y != b.y) return a.y < b.y;
              return a.z < b.z;
            });
  return dirty;
}

domain::Aabb SectionIndex::SnapshotBounds(application::SectionId id) const {
  domain::Aabb bounds = SectionBounds(id);
  bounds.min.x -= kSectionSize;
  bounds.min.y -= kSectionSize;
  bounds.min.z -= kSectionSize;
  bounds.max.x += kSectionSize;
  bounds.max.y += kSectionSize;
  bounds.max.z += kSectionSize;
  return bounds;
}

application::SectionId SectionIndex::SectionOf(domain::Vec3i point) const {
  return adapters::SectionOf(point);
}

}  // namespace glfw_learn::adapters
