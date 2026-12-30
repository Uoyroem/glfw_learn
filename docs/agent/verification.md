# Verification

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

World and touch rules are checked by tests without a window. Look at the desktop picture in `./build/bin/glfw_learn`. The phone is checked by installing the APK.

After a phone change, rebuild the APK with `./android/build_apk.sh`. The result is `build-android/glfw_learn.apk`. The user checks it on a Motorola Edge 60 Fusion.

If an invariant changes, update the matching `docs/agent/` file. If an always-on ban changed, also update `AGENTS.md` and `.cursor/rules/glfw-learn.mdc`.
