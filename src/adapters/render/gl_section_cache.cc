#include "glfw_learn/adapters/render/gl_section_cache.h"

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <iostream>
#include <stdexcept>
#include <string>

namespace glfw_learn::adapters {
namespace {

unsigned int CompileShader(unsigned int type, const std::string& source) {
  const unsigned int shader = glCreateShader(type);
  const char* text = source.c_str();
  glShaderSource(shader, 1, &text, nullptr);
  glCompileShader(shader);

  int ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    throw std::runtime_error(std::string("Shader compile failed: ") + log);
  }
  return shader;
}

unsigned int LinkProgram(unsigned int vert, unsigned int frag) {
  const unsigned int program = glCreateProgram();
  glAttachShader(program, vert);
  glAttachShader(program, frag);
  glLinkProgram(program);

  int ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetProgramInfoLog(program, sizeof(log), nullptr, log);
    throw std::runtime_error(std::string("Program link failed: ") + log);
  }
  return program;
}

}  // namespace

GlSectionCache::GlSectionCache(GLFWwindow* window, const ResourceLoader& resources)
    : window_(window) {
  const unsigned int vert =
      CompileShader(GL_VERTEX_SHADER, resources.LoadText("shaders/voxel.vert"));
  const unsigned int frag = CompileShader(
      GL_FRAGMENT_SHADER, resources.LoadText("shaders/voxel.frag"));
  program_ = LinkProgram(vert, frag);
  glDeleteShader(vert);
  glDeleteShader(frag);
}

GlSectionCache::~GlSectionCache() {
  for (auto& [_, section] : sections_) {
    Destroy(section);
  }
  if (program_ != 0) {
    glDeleteProgram(program_);
  }
}

void GlSectionCache::Upload(application::SectionId id,
                            const application::SectionMesh& mesh) {
  GpuSection& section = sections_[id];
  if (section.vao == 0) {
    glGenVertexArrays(1, &section.vao);
    glGenBuffers(1, &section.vbo);
    glGenBuffers(1, &section.ebo);
  }

  glBindVertexArray(section.vao);
  glBindBuffer(GL_ARRAY_BUFFER, section.vbo);
  glBufferData(GL_ARRAY_BUFFER,
               static_cast<GLsizeiptr>(mesh.vertices.size() *
                                       sizeof(application::MeshVertex)),
               mesh.vertices.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, section.ebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER,
               static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
               mesh.indices.data(), GL_STATIC_DRAW);

  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(application::MeshVertex),
                        reinterpret_cast<void*>(0));
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(application::MeshVertex),
                        reinterpret_cast<void*>(3 * sizeof(float)));
  glEnableVertexAttribArray(1);
  glBindVertexArray(0);

  section.index_count = static_cast<int>(mesh.indices.size());
}

bool GlSectionCache::BeginFrame() {
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  return true;
}

void GlSectionCache::Draw(const application::Mat4& view_projection) {
  glUseProgram(program_);
  const int location = glGetUniformLocation(program_, "vp");
  glUniformMatrix4fv(location, 1, GL_FALSE, view_projection.m);

  for (const auto& [_, section] : sections_) {
    if (section.index_count == 0) {
      continue;
    }
    glBindVertexArray(section.vao);
    glDrawElements(GL_TRIANGLES, section.index_count, GL_UNSIGNED_INT, nullptr);
  }

  glBindVertexArray(0);
  glUseProgram(0);
}

void GlSectionCache::EndFrame() {
  glfwSwapBuffers(window_);
}

void GlSectionCache::Destroy(GpuSection& section) {
  if (section.ebo != 0) {
    glDeleteBuffers(1, &section.ebo);
  }
  if (section.vbo != 0) {
    glDeleteBuffers(1, &section.vbo);
  }
  if (section.vao != 0) {
    glDeleteVertexArrays(1, &section.vao);
  }
  section = {};
}

}  // namespace glfw_learn::adapters
