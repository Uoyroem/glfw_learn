# Android

- Build: `./android/build_apk.sh`. Result: `build-android/glfw_learn.apk`.
- The phone needs arm64 and Vulkan 1.0. The screen is landscape.
- The native thread must take Android events. Never wait forever for a frame acquire, a Vulkan signal, a physics snapshot, or the mesh worker: otherwise the system reports that the app is not responding.
- Launch polls events before `RunSession` and during the first demo mesh upload. The first mesh must finish well under the ANR window.
- `VK_SUBOPTIMAL_KHR` after presenting a frame is not a reason to leave `android_main`. Rebuild the swapchain when it is `OUT_OF_DATE`, and do not rebuild it on every frame.
- Session stop, an exception, and `TERM_WINDOW` wake the physics and mesh threads and `join` them before destroying `World` and the GPU cache. `MeshRuntime::Stop()` joins the sample pool with the mesh worker. Threads live for one session. `TERM_WINDOW` does not destroy the GPU until `RunSession` has returned. Never wait forever for the cache fill, the sample pool, or the mesh worker.
- If the system takes the window, the world starts over on return. The new session builds a new mesher and an empty light cache.
- Menu Exit finishes the Android activity. It does not treat Exit as `TERM_WINDOW` alone, because that path starts the world over when the window returns.
- After a phone change, rebuild the APK. The user checks it on a Motorola Edge 60 Fusion.
