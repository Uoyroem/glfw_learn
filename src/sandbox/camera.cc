#include "glfw_learn/sandbox/camera.h"

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace glfw_learn::sandbox {

Camera::Camera(float aspect, float speed, float sensitivity)
    : aspect_(aspect), speed_(speed), sensitivity_(sensitivity) {
  Update(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

void Camera::SetAspect(float aspect) {
  if (aspect > 0.0f) {
    aspect_ = aspect;
  }
}

void Camera::SetSpeed(float speed) {
  if (speed > 0.0f) {
    speed_ = speed;
  }
}

void Camera::Update(float delta_time, float move_x, float move_y, float move_z,
                    float mouse_dx, float mouse_dy) {
  yaw_ += mouse_dx * sensitivity_;
  pitch_ = std::clamp(pitch_ + mouse_dy * sensitivity_, -89.0f, 89.0f);

  const float yaw = glm::radians(yaw_);
  const float pitch = glm::radians(pitch_);
  forward_[0] = std::cos(yaw) * std::cos(pitch);
  forward_[1] = std::sin(pitch);
  forward_[2] = std::sin(yaw) * std::cos(pitch);

  const glm::vec3 forward = glm::normalize(
      glm::vec3(forward_[0], forward_[1], forward_[2]));
  const glm::vec3 right =
      glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
  right_[0] = right.x;
  right_[1] = right.y;
  right_[2] = right.z;
  forward_[0] = forward.x;
  forward_[1] = forward.y;
  forward_[2] = forward.z;

  position_[0] += (right.x * move_x + forward.x * move_z) * speed_ * delta_time;
  position_[1] += move_y * speed_ * delta_time;
  position_[2] += (right.z * move_x + forward.z * move_z) * speed_ * delta_time;
  Rebuild();
}

application::Mat4 Camera::ViewProjection() const { return view_projection_; }

void Camera::Position(float& x, float& y, float& z) const {
  x = position_[0];
  y = position_[1];
  z = position_[2];
}

void Camera::Forward(float& x, float& y, float& z) const {
  x = forward_[0];
  y = forward_[1];
  z = forward_[2];
}

void Camera::Right(float& x, float& y, float& z) const {
  x = right_[0];
  y = right_[1];
  z = right_[2];
}

void Camera::Rebuild() {
  const float cells = static_cast<float>(domain::kCellsPerMeter);
  const glm::vec3 position(position_[0] * cells, position_[1] * cells,
                           position_[2] * cells);
  const glm::vec3 forward(forward_[0], forward_[1], forward_[2]);
  const glm::mat4 view = glm::lookAt(position, position + forward,
                                    glm::vec3(0.0f, 1.0f, 0.0f));
  const glm::mat4 projection = glm::perspective(
      glm::radians(60.0f), aspect_,
      static_cast<float>(domain::kCameraNearMeters) * cells,
      static_cast<float>(domain::kCameraFarMeters) * cells);
  const glm::mat4 vp = projection * view;
  const float* values = glm::value_ptr(vp);
  std::copy(values, values + 16, view_projection_.m);
}

}  // namespace glfw_learn::sandbox
