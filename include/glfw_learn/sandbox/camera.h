#pragma once

#include "glfw_learn/application/ports.h"
#include "glfw_learn/domain/types.h"

namespace glfw_learn::sandbox {

class Camera {
 public:
  Camera(float aspect, float speed, float sensitivity);

  void SetAspect(float aspect);
  void SetSpeed(float speed);
  void Update(float delta_time, float move_x, float move_y, float move_z,
              float mouse_dx, float mouse_dy);
  application::Mat4 ViewProjection() const;
  void Position(float& x, float& y, float& z) const;
  void Forward(float& x, float& y, float& z) const;
  void Right(float& x, float& y, float& z) const;

 private:
  void Rebuild();

  float aspect_ = 1.0f;
  float speed_ = static_cast<float>(domain::kCameraSpeedMps);
  float sensitivity_ = 0.12f;
  float yaw_ = -90.0f;
  float pitch_ = -35.0f;
  float position_[3]{2.5f, 4.0f, 7.5f};
  float forward_[3]{};
  float right_[3]{};
  application::Mat4 view_projection_{};
};

}  // namespace glfw_learn::sandbox
