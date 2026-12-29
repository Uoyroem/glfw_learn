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

GlSectionCache::GlSectionCache(GLFWwindow* window,
                               const ResourceLoader& resources)
    : window_(window) {
  const unsigned int vert =
      CompileShader(GL_VERTEX_SHADER, resources.LoadText("shaders/voxel.vert"));
  const unsigned int frag = CompileShader(
      GL_FRAGMENT_SHADER, resources.LoadText("shaders/voxel.frag"));
  program_ = LinkProgram(vert, frag);
  glDeleteShader(vert);
  glDeleteShader(frag);

  const unsigned int hud_vert =
      CompileShader(GL_VERTEX_SHADER, resources.LoadText("shaders/hud.vert"));
  const unsigned int hud_frag =
      CompileShader(GL_FRAGMENT_SHADER, resources.LoadText("shaders/hud.frag"));
  hud_program_ = LinkProgram(hud_vert, hud_frag);
  glDeleteShader(hud_vert);
  glDeleteShader(hud_frag);
  glGenVertexArrays(1, &hud_vao_);
  glGenBuffers(1, &hud_vbo_);
}

GlSectionCache::~GlSectionCache() {
  for (auto& [_, section] : sections_) {
    Destroy(section);
  }
  if (program_ != 0) {
    glDeleteProgram(program_);
  }
  if (hud_vbo_ != 0) {
    glDeleteBuffers(1, &hud_vbo_);
  }
  if (hud_vao_ != 0) {
    glDeleteVertexArrays(1, &hud_vao_);
  }
  if (hud_program_ != 0) {
    glDeleteProgram(hud_program_);
  }
}

void GlSectionCache::Upload(application::SectionId id,
                            const application::SectionMesh& mesh) {
  GpuSection& section = sections_[id];
  if (mesh.vertices.empty() || mesh.indices.empty()) {
    section.index_count = 0;
    return;
  }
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
               mesh.vertices.empty() ? nullptr : mesh.vertices.data(),
               GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, section.ebo);
  glBufferData(
      GL_ELEMENT_ARRAY_BUFFER,
      static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
      mesh.indices.empty() ? nullptr : mesh.indices.data(), GL_STATIC_DRAW);

  if (!section.attribs_ready) {
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          sizeof(application::MeshVertex),
                          reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
                          sizeof(application::MeshVertex),
                          reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    section.attribs_ready = true;
  }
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

void GlSectionCache::DrawOverlay(
    const std::vector<application::HudRect>& rects) {
  if (rects.empty() || hud_program_ == 0) {
    return;
  }

  struct HudVertex {
    float x;
    float y;
    float r;
    float g;
    float b;
    float a;
  };
  std::vector<HudVertex> vertices;
  vertices.reserve(rects.size() * 6);
  for (const application::HudRect& rect : rects) {
    const float x0 = rect.x * 2.0f - 1.0f;
    const float x1 = (rect.x + rect.w) * 2.0f - 1.0f;
    const float y0 = 1.0f - rect.y * 2.0f;
    const float y1 = 1.0f - (rect.y + rect.h) * 2.0f;
    const HudVertex corners[4] = {
        {x0, y0, rect.r, rect.g, rect.b, rect.a},
        {x1, y0, rect.r, rect.g, rect.b, rect.a},
        {x1, y1, rect.r, rect.g, rect.b, rect.a},
        {x0, y1, rect.r, rect.g, rect.b, rect.a},
    };
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int index : order) {
      vertices.push_back(corners[index]);
    }
  }

  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(hud_program_);
  glBindVertexArray(hud_vao_);
  glBindBuffer(GL_ARRAY_BUFFER, hud_vbo_);
  glBufferData(GL_ARRAY_BUFFER,
               static_cast<GLsizeiptr>(vertices.size() * sizeof(HudVertex)),
               vertices.data(), GL_DYNAMIC_DRAW);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(HudVertex),
                        reinterpret_cast<void*>(0));
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(HudVertex),
                        reinterpret_cast<void*>(2 * sizeof(float)));
  glEnableVertexAttribArray(1);
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
  glBindVertexArray(0);
  glUseProgram(0);
  glDisable(GL_BLEND);
  glEnable(GL_CULL_FACE);
  glEnable(GL_DEPTH_TEST);
}

void GlSectionCache::EndFrame() { glfwSwapBuffers(window_); }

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
