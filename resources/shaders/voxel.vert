#version 420 core
layout (location = 0) in vec3 position;
layout (location = 1) in vec3 color;
uniform mat4 vp;

out vec3 vcolor;

void main() {
  vcolor = color;
  gl_Position = vp * vec4(position, 1.0);
}
