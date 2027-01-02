#include "glfw_learn/application/presentation_runtime.h"

#include <algorithm>
#include <utility>

namespace glfw_learn::application {
namespace {

bool IsStructural(domain::ChangeKind kind) {
  return kind == domain::ChangeKind::Created ||
         kind == domain::ChangeKind::Removed ||
         kind == domain::ChangeKind::FaceChanged ||
         kind == domain::ChangeKind::LightUpdated;
}

bool SameMesh(const application::SectionMesh& a,
              const application::SectionMesh& b) {
  if (a.indices != b.indices || a.vertices.size() != b.vertices.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.vertices.size(); ++i) {
    const application::MeshVertex& left = a.vertices[i];
    const application::MeshVertex& right = b.vertices[i];
    if (left.x != right.x || left.y != right.y || left.z != right.z ||
        left.r != right.r || left.g != right.g || left.b != right.b) {
      return false;
    }
  }
  return true;
}

}  // namespace

PresentationRuntime::PresentationRuntime(ISectionIndex& sections,
                                         IMesher& mesher, IGpuCache& gpu)
    : sections_(sections), mesher_(mesher), gpu_(gpu) {}

void PresentationRuntime::MarkDirty(SectionId id, std::uint64_t generation,
                                    bool structural) {
  SectionState& state = states_[id];
  state.target_generation = std::max(state.target_generation, generation);
  state.target_epoch = std::max(state.target_epoch, mesh_epoch_);
  state.structural = state.structural || structural;
  dirty_.insert(id);
}

bool PresentationRuntime::NeedsRebuild(
    SectionId id, const std::vector<domain::Voxel>* voxels) const {
  if (voxels == nullptr) {
    return true;
  }
  const auto found = states_.find(id);
  if (found != states_.end() && found->second.gpu_generation > 0) {
    return true;
  }
  if (dirty_.count(id) != 0) {
    return true;
  }
  for (const domain::Voxel& voxel : *voxels) {
    if (sections_.SectionOf(voxel.origin) == id) {
      return true;
    }
  }
  return false;
}

void PresentationRuntime::Merge(const std::vector<domain::WorldChange>& journal,
                                std::uint64_t generation,
                                const std::vector<domain::Voxel>* voxels) {
  if (journal.empty()) {
    last_merged_generation_ = std::max(last_merged_generation_, generation);
    return;
  }

  std::unordered_set<SectionId, SectionIdHash> structural;
  for (const domain::WorldChange& change : journal) {
    if (!IsStructural(change.kind)) {
      continue;
    }
    const std::vector<SectionId> ids =
        sections_.DirtySections(std::vector<domain::WorldChange>{change});
    structural.insert(ids.begin(), ids.end());
  }

  const std::vector<SectionId> dirty = sections_.DirtySections(journal);
  for (const SectionId id : dirty) {
    if (!NeedsRebuild(id, voxels)) {
      continue;
    }
    MarkDirty(id, generation, structural.count(id) != 0);
  }
  last_merged_generation_ = std::max(last_merged_generation_, generation);
}

void PresentationRuntime::InvalidateMeshes(const WorldSnapshot& snapshot) {
  ++mesh_epoch_;
  std::unordered_set<SectionId, SectionIdHash> occupied;
  for (const domain::Voxel& voxel : snapshot.voxels) {
    occupied.insert(sections_.SectionOf(voxel.origin));
  }
  for (auto& [id, state] : states_) {
    if (occupied.count(id) == 0 && state.gpu_generation == 0) {
      continue;
    }
    state.target_generation =
        std::max(state.target_generation, snapshot.generation);
    state.target_epoch = mesh_epoch_;
    state.structural = true;
    if (state.mesh_ready && state.ready_epoch < mesh_epoch_) {
      state.mesh_ready = false;
      state.ready_mesh = {};
    }
    dirty_.insert(id);
  }
  for (const SectionId id : occupied) {
    if (states_.find(id) == states_.end()) {
      MarkDirty(id, snapshot.generation, true);
    }
  }
}

void PresentationRuntime::Bootstrap(const WorldSnapshot& snapshot,
                                    const std::function<void()>& pump) {
  if (pump) {
    pump();
  }
  Merge(snapshot.changes, snapshot.generation, &snapshot.voxels);
  const std::vector<SectionId> dirty = OrderedDirty();
  for (const SectionId id : dirty) {
    if (pump) {
      pump();
    }
    mesher_.PrepareSnapshot(snapshot.voxels, snapshot.generation);
    const std::vector<domain::Voxel> section_voxels =
        VoxelsForSectionMesh(snapshot.voxels, sections_.SnapshotBounds(id));
    SectionMesh built =
        mesher_.Build(id, section_voxels, snapshot.generation);
    gpu_.Upload(id, built);
    SectionState& state = states_[id];
    state.gpu_mesh = std::move(built);
    state.gpu_generation = snapshot.generation;
    state.gpu_epoch = mesh_epoch_;
    state.target_epoch = mesh_epoch_;
    state.mesh_pending = false;
    state.mesh_ready = false;
    state.structural = false;
    dirty_.erase(id);
  }
  if (pump) {
    pump();
  }
}

std::vector<SectionId> PresentationRuntime::OrderedDirty() const {
  std::vector<SectionId> ids(dirty_.begin(), dirty_.end());
  std::sort(ids.begin(), ids.end(), [this](SectionId a, SectionId b) {
    const bool a_structural = states_.at(a).structural;
    const bool b_structural = states_.at(b).structural;
    if (a_structural != b_structural) {
      return a_structural;
    }
    return a < b;
  });
  return ids;
}

void PresentationRuntime::Dispatch(
    MeshRuntime& mesh, const std::shared_ptr<const WorldSnapshot>& snapshot) {
  if (!snapshot) {
    return;
  }
  for (const SectionId id : OrderedDirty()) {
    SectionState& state = states_[id];
    if (state.mesh_ready && state.ready_generation >= state.target_generation &&
        state.ready_epoch >= state.target_epoch) {
      continue;
    }
    if (state.mesh_pending || mesh.Busy(id)) {
      state.mesh_pending = true;
      continue;
    }
    state.mesh_pending = true;
    mesh.Submit(snapshot, id, snapshot->generation, mesh_epoch_);
  }
}

void PresentationRuntime::AcceptReady(SectionId id, std::uint64_t generation,
                                      SectionMesh mesh, std::uint64_t epoch) {
  auto found = states_.find(id);
  if (found == states_.end()) {
    return;
  }
  SectionState& state = found->second;
  state.mesh_pending = false;
  if (epoch < mesh_epoch_) {
    return;
  }
  if (epoch < state.gpu_epoch ||
      (epoch == state.gpu_epoch && generation <= state.gpu_generation)) {
    return;
  }
  if (state.mesh_ready &&
      (epoch < state.ready_epoch ||
       (epoch == state.ready_epoch && generation < state.ready_generation))) {
    return;
  }
  state.mesh_ready = true;
  state.ready_generation = generation;
  state.ready_epoch = epoch;
  state.ready_mesh = std::move(mesh);
}

void PresentationRuntime::Collect(MeshRuntime& mesh) {
  const std::vector<MeshResult> ready = mesh.DrainReady();
  for (MeshResult result : ready) {
    AcceptReady(result.id, result.generation, std::move(result.mesh),
                result.epoch);
  }
  for (auto& [id, state] : states_) {
    if (state.mesh_pending && !mesh.Busy(id) && !state.mesh_ready) {
      state.mesh_pending = false;
    }
  }
}

int PresentationRuntime::UploadReady(int limit) {
  int uploaded = 0;
  for (const SectionId id : OrderedDirty()) {
    if (limit >= 0 && uploaded >= limit) {
      break;
    }
    SectionState& state = states_[id];
    if (!state.mesh_ready || state.ready_epoch < mesh_epoch_ ||
        state.ready_epoch < state.gpu_epoch ||
        (state.ready_epoch == state.gpu_epoch &&
         state.ready_generation <= state.gpu_generation)) {
      continue;
    }
    if (!SameMesh(state.gpu_mesh, state.ready_mesh)) {
      gpu_.Upload(id, state.ready_mesh);
      state.gpu_mesh = std::move(state.ready_mesh);
    }
    state.gpu_generation = state.ready_generation;
    state.gpu_epoch = state.ready_epoch;
    state.mesh_ready = false;
    state.ready_mesh = {};
    if (state.gpu_generation >= state.target_generation &&
        state.gpu_epoch >= state.target_epoch) {
      state.structural = false;
      dirty_.erase(id);
    }
    ++uploaded;
  }
  return uploaded;
}

bool PresentationRuntime::Dirty(SectionId id) const {
  return dirty_.count(id) != 0;
}

std::size_t PresentationRuntime::DirtyCount() const { return dirty_.size(); }

std::uint64_t PresentationRuntime::TargetGeneration(SectionId id) const {
  const auto found = states_.find(id);
  return found == states_.end() ? 0 : found->second.target_generation;
}

}  // namespace glfw_learn::application
