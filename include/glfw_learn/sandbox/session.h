#pragma once

#include <vector>

#include "glfw_learn/application/ports.h"

namespace glfw_learn::sandbox {

struct UiInput {
  float x = 0;
  float y = 0;
  bool pressed = false;
  bool toggle = false;
};

struct FrameInput {
  float move_x = 0;
  float move_y = 0;
  float move_z = 0;
  float look_dx = 0;
  float look_dy = 0;
  bool paint = false;
  int push_x = 0;
  int push_y = 0;
  int push_z = 0;
  int push_forward = 0;
  int push_strafe = 0;
  int impact_force = 0;
};

class ISessionHost {
 public:
  virtual ~ISessionHost() = default;
  virtual bool ShouldClose() const = 0;
  virtual bool CanDraw() const = 0;
  virtual void PollEvents() = 0;
  virtual float TimeSeconds() const = 0;
  virtual int Width() const = 0;
  virtual int Height() const = 0;
  virtual FrameInput SampleInput() = 0;
  virtual UiInput SampleUi() { return {}; }
  virtual void SetAiming(bool aiming) { (void)aiming; }
  virtual void SetMenuOpen(bool open) { (void)open; }
  virtual void RequestClose() {}
  virtual bool ShowTouchHud() const = 0;
  virtual std::vector<application::HudRect> TouchHud() const = 0;
};

void RunSession(application::IWorldStore& store,
                application::ISectionIndex& sections,
                application::IMesher& mesher, application::IGpuCache& gpu,
                application::IRenderer& renderer, ISessionHost& host);

}  // namespace glfw_learn::sandbox
