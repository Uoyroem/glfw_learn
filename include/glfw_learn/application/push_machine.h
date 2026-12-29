#pragma once

#include "glfw_learn/domain/types.h"

namespace glfw_learn::application {

// Short tap waits for release, then emits one sharp impulse. Hold past
// kSharpPushSeconds sends a calm push every physics step. A sharp impulse
// produced on a frame with no physics step stays pending until a step runs.
class PushMachine {
 public:
  domain::PushIntent Advance(bool pushing, domain::PushIntent held,
                             float frame_dt);
  bool TakeSharp(domain::PushIntent& sharp);
  float HoldSeconds() const { return hold_; }

 private:
  float hold_ = 0.0f;
  domain::VoxelId last_id_ = 0;
  domain::PushIntent last_held_{};
  domain::PushIntent pending_sharp_{};
};

}  // namespace glfw_learn::application
