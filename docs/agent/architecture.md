# Architecture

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

Domain does not know GLFW, Android, OpenGL, Vulkan, or GPU buffer size. Add a new platform as an adapter. Do not pull it into `World`.

EnTT may be included only in domain `.cc` files and internal domain headers. Public `world.h` does not expose the registry.

The menu lives in the `ui` layer. That layer does not know GLFW or Android: it receives screen size and a pointer, and returns `HudRect`s. OpenGL and Vulkan only draw that list. Settings values live in `ui`. Domain does not know the menu, settings, or FPS.

An adapter section is 4 m and converts with the grid. It is not the voxel size.

Both GPU adapters implement the same `IGpuCache` and `IRenderer` ports.

The world is the source of truth. Graphics only draw section meshes that are already built.

Later world mechanics belong in domain, not in the frame loop.
