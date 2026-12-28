#pragma once

#include <filesystem>
#include <string>

namespace glfw_learn::adapters {

class ResourceLoader {
 public:
  explicit ResourceLoader(std::filesystem::path root) : root_(std::move(root)) {}
  std::string LoadText(const std::filesystem::path& relative) const;

 private:
  std::filesystem::path root_;
};

}  // namespace glfw_learn::adapters
