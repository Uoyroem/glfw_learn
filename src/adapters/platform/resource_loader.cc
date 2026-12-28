#include "glfw_learn/adapters/platform/resource_loader.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace glfw_learn::adapters {

std::string ResourceLoader::LoadText(
    const std::filesystem::path& relative) const {
  const std::filesystem::path path = root_ / relative;
  std::ifstream file{path};
  if (!file) {
    throw std::runtime_error("Failed to open resource: " + path.string());
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

}  // namespace glfw_learn::adapters
