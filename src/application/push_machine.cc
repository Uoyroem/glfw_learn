#include "glfw_learn/application/push_machine.h"

namespace glfw_learn::application {

domain::PushIntent PushMachine::Advance(bool pushing, domain::PushIntent held,
                                        float frame_dt) {
  domain::PushIntent intent{};
  if (pushing) {
    hold_ += frame_dt;
    last_id_ = held.id;
    last_held_ = held;
    last_held_.active = true;
    last_held_.sharp = false;
    if (hold_ >= static_cast<float>(domain::kSharpPushSeconds)) {
      intent = last_held_;
    }
    return intent;
  }

  if (hold_ > 0.0f && hold_ < static_cast<float>(domain::kSharpPushSeconds) &&
      last_id_ != 0) {
    pending_sharp_ = last_held_;
    pending_sharp_.active = true;
    pending_sharp_.sharp = true;
    hold_ = 0.0f;
    return intent;
  }

  hold_ = 0.0f;
  return intent;
}

bool PushMachine::TakeSharp(domain::PushIntent& sharp) {
  if (!pending_sharp_.active) {
    return false;
  }
  sharp = pending_sharp_;
  pending_sharp_ = {};
  return true;
}

}  // namespace glfw_learn::application
