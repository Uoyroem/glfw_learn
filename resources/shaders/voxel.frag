#version 420 core

in vec3 vcolor;
out vec4 frag_color;

void main() {
  frag_color = vec4(vcolor, 1.0);
}
