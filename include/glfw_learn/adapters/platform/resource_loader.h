#pragma once

#include <filesystem>
#include <string>

namespace glfw_learn::adapters {

class ResourceLoader {
 public:
  explicit ResourceLoader(std::filesystem::path root) : root_(std::move(root)) {}
  std::string LoadText(const std::filesystem::path& relative) const;
  const std::filesystem::path& Root() const { return root_; }

 private:
  std::filesystem::path root_;
};

}  // namespace glfw_learn::adapters
