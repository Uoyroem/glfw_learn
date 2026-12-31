# Verification

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

World and touch rules are checked by tests without a window. The same tests time the demo first mesh and a batch of light samples so a multi-second launch stall fails the suite. They also time warmed remesh after a one-cell top-crate, lower-stack, and lamp-crate move, and they check that a warmed cache remesh matches a cold remesh of the same snapshot. Font, menu, settings, lighting remesh, and FPS checks also run without a window. Look at the desktop picture in `./build/bin/glfw_learn`: three-line menu icon, pause, settings, font, and FPS. Desktop startup must finish well under 5 s. The phone is checked by installing the APK.

After a phone change, rebuild the APK with `./android/build_apk.sh`. The result is `build-android/glfw_learn.apk`. The user checks it on a Motorola Edge 60 Fusion.

If an invariant changes, update the matching `docs/agent/` file. If an always-on ban changed, also update `AGENTS.md` and `.cursor/rules/glfw-learn.mdc`.
