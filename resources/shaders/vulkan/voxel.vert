#version 450

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;

layout(push_constant) uniform PushConstants {
  mat4 vp;
} pc;

layout(location = 0) out vec3 vcolor;

void main() {
  vcolor = color;
  vec4 clip = pc.vp * vec4(position, 1.0);
  clip.z = (clip.z + clip.w) * 0.5;
  gl_Position = clip;
}
