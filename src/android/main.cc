#include <android/asset_manager.h>
#include <android/log.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include "android/android_host.h"
#include "android/android_surface.h"
#include "glfw_learn/adapters/memory/memory_world_store.h"
#include "glfw_learn/adapters/mesh/naive_mesher.h"
#include "glfw_learn/adapters/platform/resource_loader.h"
#include "glfw_learn/adapters/render/vulkan_section_cache.h"
#include "glfw_learn/adapters/sections/section_index.h"
#include "glfw_learn/sandbox/session.h"

namespace {
namespace fs = std::filesystem;

void CopyAsset(AAssetManager* manager, const char* name, const fs::path& dest) {
  AAsset* asset = AAssetManager_open(manager, name, AASSET_MODE_BUFFER);
  if (asset == nullptr) {
    throw std::runtime_error(std::string("Missing Android asset: ") + name);
  }
  const void* data = AAsset_getBuffer(asset);
  const auto size = static_cast<std::streamsize>(AAsset_getLength(asset));
  fs::create_directories(dest.parent_path());
  std::ofstream out(dest, std::ios::binary);
  if (data != nullptr && size > 0) {
    out.write(static_cast<const char*>(data), size);
  }
  AAsset_close(asset);
  if (!out) {
    throw std::runtime_error("Failed to write " + dest.string());
  }
}

fs::path ExtractResources(android_app* app) {
  if (app->activity->internalDataPath == nullptr) {
    throw std::runtime_error("Android internal data path is unavailable");
  }
  const fs::path root = fs::path(app->activity->internalDataPath) / "resources";
  AAssetManager* manager = app->activity->assetManager;
  const char* assets[] = {
      "shaders/voxel.vert.spv",
      "shaders/voxel.frag.spv",
      "shaders/hud.vert.spv",
      "shaders/hud.frag.spv",
  };
  for (const char* asset : assets) {
    CopyAsset(manager, asset, root / asset);
  }
  return root;
}

void OnCommand(android_app* app, int32_t command) {
  static_cast<glfw_learn::sandbox::AndroidSessionHost*>(app->userData)
      ->HandleCommand(command);
}

int32_t OnInput(android_app* app, AInputEvent* event) {
  return static_cast<glfw_learn::sandbox::AndroidSessionHost*>(app->userData)
      ->HandleInput(event);
}

}  // namespace

extern "C" void android_main(android_app* app) {
  app->onAppCmd = OnCommand;
  app->onInputEvent = OnInput;

  glfw_learn::sandbox::AndroidSessionHost host(app);
  app->userData = &host;

  try {
    const glfw_learn::adapters::ResourceLoader resources(ExtractResources(app));
    while (app->destroyRequested == 0) {
      try {
        while (app->window == nullptr && app->destroyRequested == 0) {
          host.PollEvents();
        }
        if (app->destroyRequested != 0) {
          break;
        }

        std::unique_ptr<glfw_learn::adapters::AndroidVulkanSurface> surface;
        std::unique_ptr<glfw_learn::adapters::VulkanSectionCache> gpu;
        host.SetOnWindowClosed([] {});
        host.Rearm();
        surface = std::make_unique<glfw_learn::adapters::AndroidVulkanSurface>(
            app->window);
        gpu = std::make_unique<glfw_learn::adapters::VulkanSectionCache>(
            *surface, resources);
        glfw_learn::adapters::MemoryWorldStore store;
        glfw_learn::adapters::SectionIndex sections;
        glfw_learn::adapters::NaiveMesher mesher;
        __android_log_print(ANDROID_LOG_INFO, "glfw_learn", "session start");
        host.PollEvents();
        glfw_learn::sandbox::RunSession(store, sections, mesher, *gpu, *gpu,
                                        host);
        gpu.reset();
        surface.reset();
        if (host.WantsExit()) {
          while (app->destroyRequested == 0) {
            host.PollEvents();
          }
          break;
        }
      } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, "glfw_learn", "%s",
                            error.what());
        host.Rearm();
        while (app->destroyRequested == 0 && app->window == nullptr) {
          host.PollEvents();
        }
      }
    }
  } catch (const std::exception& error) {
    __android_log_print(ANDROID_LOG_ERROR, "glfw_learn", "%s", error.what());
    while (app->destroyRequested == 0) {
      host.PollEvents();
    }
  }
}
