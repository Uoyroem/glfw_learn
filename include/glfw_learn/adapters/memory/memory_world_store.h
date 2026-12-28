#pragma once

#include "glfw_learn/application/ports.h"

namespace glfw_learn::adapters {

class MemoryWorldStore final : public application::IWorldStore {
 public:
  domain::World& GetWorld() override { return world_; }
  const domain::World& GetWorld() const override { return world_; }
  std::vector<domain::WorldChange> DrainChanges() override {
    return world_.DrainChanges();
  }

 private:
  domain::World world_;
};

}  // namespace glfw_learn::adapters
