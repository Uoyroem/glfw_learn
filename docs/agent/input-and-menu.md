# Input and menu

The shared loop is `RunSession` in `src/sandbox/session.cc`. The host supplies `FrameInput`.

- Desktop: `GlfwSessionHost`. Arrow keys push relative to look, including diagonal. `Page Up` / `Page Down` stay vertical.
- The camera is continuous in meters, not stepped on the grid. Default speed is 3 m/s, near is 0.05 m, far is 50 m. Settings can change speed from 1 to 6 m/s. The stick, WASD, and up/down buttons must move the player noticeably.
- Phone: `AndroidSessionHost` and `TouchControls`. The orange cross pushes relative to the camera, including diagonal. Up and down stay vertical. A short cross press is a sharp push; a hold is a calm push.
- Aim is a ray from the camera center, 20 m long. Phone push buttons appear only when the ray hits a voxel.
- On desktop, hit buttons are keys `1`, `2`, `3`. They are 1/2/3 depth steps of the aimed voxel threshold. On the phone, when aiming, three purple buttons appear; brighter means a stronger hit. Hold does not repeat the hit.

Do not add ImGui yet. It will be needed later as a desktop editor debug panel. The phone game HUD and the shared menu are drawn as `HudRect`s.

- One menu serves desktop and phone. Closed play shows a three-line icon in the top-right box, and an FPS readout at the top-left while that setting is on. On desktop the menu is opened by `Esc`, on the phone by the icon. While pause or settings is open, walking, look, and push do not work.
- Pause items: continue, settings, exit. Split and merge are world operations; they are not on the menu. Hit keys `1/2/3` still split by impact.
- Settings is one screen: lighting off or grid; grid-light quality 4, 8, or 16 only while grid lighting is on; FPS visibility; camera speed. Labels are Russian. Settings are not saved.
- `Esc` on pause closes to play. `Esc` on settings returns to pause. Back on settings also returns to pause.
- Exit asks the host to close. Desktop closes the window. Phone finishes the Android activity.
- `ui` owns the settings values and still returns only `HudRect`s. The session applies camera speed, FPS visibility, and a lighting remesh.
