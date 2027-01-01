# glfw_learn

Agent memory. `README.md` describes the build and controls for a person. This file holds the rules that must not break while the project grows. Topic detail lives in `docs/agent/`.

## What this is

A learning voxel prototype in C++20. The world is the source of truth. Graphics only draw section meshes that are already built.

Layers go inward only:

```text
sandbox, GLFW, Android, OpenGL, Vulkan
        ↓
adapters
        ↓
application
        ↓
domain
```

Domain does not know GLFW, Android, OpenGL, Vulkan, or GPU buffer size. Add a new platform as an adapter. Do not pull it into `World`. EnTT may be included only in domain `.cc` files and internal domain headers. Public `world.h` does not expose the registry.

The menu lives in the `ui` layer. That layer does not know GLFW or Android: it receives screen size and a pointer, and returns `HudRect`s. OpenGL and Vulkan only draw that list.

## Always-on rules

- Grid resolution is `kGridResolution`, currently 64. There are six levels, size 2 through 64. Move step `kGridStep` is 1 cell of that grid. Level 1 gives size 2 and is 0.5 m, so 1 m is 64 cells now. A larger size is a smaller voxel.
- A voxel moves only by a grid step on one axis. Player push follows camera horizontal, including diagonal. A physics chain shove shares momentum by mass and speed. A cell step happens only when the remainder reaches one cell. A heavier voxel then moves more slowly. A lighter voxel keeps its post-contact speed. There is no elastic bounce.
- After the physics worker starts, the main thread does not call `GetWorld()`, `DrainChanges()`, `StepPhysics`, `Push`, `Impact`, `Split`, `Merge`, or `SetFace`.
- Do not add ImGui yet.
- On Android, never wait forever for a frame, a Vulkan signal, a physics snapshot, or the mesh worker. Do not leave the loop because of `VK_SUBOPTIMAL_KHR`.
- Later world mechanics belong in domain, not in the frame loop.

## Detail files

Read the matching file before changing that area:

- `docs/agent/architecture.md` — layers, adapters, EnTT, UI
- `docs/agent/grid-and-light.md` — grid, voxel size, face culling, light, mesher samples
- `docs/agent/physics.md` — motion, friction, runtime, snapshot, split, merge, impact
- `docs/agent/input-and-menu.md` — session hosts, push, aim, menu
- `docs/agent/android.md` — APK, waits, swapchain, thread join
- `docs/agent/verification.md` — cmake, ctest, desktop binary, phone APK

## Checks

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

World and touch rules are checked by tests without a window. Look at the desktop picture in `./build/bin/glfw_learn`. The phone is checked by installing the APK. After a phone change, rebuild the APK.

If an invariant changes, update the matching `docs/agent/` file. If an always-on ban changed, also update this file and `.cursor/rules/glfw-learn.mdc`.
