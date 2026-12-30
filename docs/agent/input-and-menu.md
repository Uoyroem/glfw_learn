# Input and menu

The shared loop is `RunSession` in `src/sandbox/session.cc`. The host supplies `FrameInput`.

- Desktop: `GlfwSessionHost`. Arrow keys push relative to look, including diagonal. `Page Up` / `Page Down` stay vertical.
- The camera is continuous in meters, not stepped on the grid. Speed is 3 m/s, near is 0.05 m, far is 50 m. The stick, WASD, and up/down buttons must move the player noticeably.
- Phone: `AndroidSessionHost` and `TouchControls`. The orange cross pushes relative to the camera, including diagonal. Up and down stay vertical. A short cross press is a sharp push; a hold is a calm push.
- Aim is a ray from the camera center, 20 m long. Phone push buttons appear only when the ray hits a voxel.
- On desktop, hit buttons are keys `1`, `2`, `3`. They are 1/2/3 depth steps of the aimed voxel threshold. On the phone, when aiming, three purple buttons appear; brighter means a stronger hit. Hold does not repeat the hit.

Do not add ImGui yet. It will be needed later as a desktop editor debug panel. The phone game HUD and the shared menu are drawn as `HudRect`s.

- One menu serves desktop and phone. On desktop it is opened by `Esc`, on the phone by the `МЕНЮ` button. While the menu is open, walking, look, and push do not work.
- Current menu items: split the aimed voxel, merge its octet, continue.
