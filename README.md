# Deadlock MVM

An in-game cinematic camera for Deadlock replays. Free camera, smooth camera paths, replay controls, and experimental recording tools.

## Download

**[Download 1.0 for Windows](https://github.com/m4rc3lsowhat/Deadlock-MVM/releases/latest)**

Extract the whole ZIP and run `DeadlockMVM.Launcher.exe`. Requires Windows x64, Deadlock in Direct3D 11, and the Visual C++ x64 runtime. .NET is included.

For local replays only; keep the launcher's default `-insecure` setting.

Local portable builds: run `package-release.ps1` to produce a compact ZIP under
`release/portable-<timestamp>/`. These builds bundle .NET and the native C++
runtime, and need no separate runtime installer. See [BUILDING.md](BUILDING.md).
The public 1.0 download was refreshed with this compact build on September 9, 2026.

## In-house Reshade (source build)

Press **Tab** for the centered Record / Passes / Keybinds menu. Press **Caps Lock** for the separate top-right Effects panel containing Fog and the built-in grading, bloom, LUT, sharpening, vignette and grain controls. The timeline and camera-path layout remain in their original positions.

Both the launcher's Advanced > Keybinds section and the effects panel's Keybinds tab expose all 36 configured keyboard shortcuts: movement, lens roll, replay, camera/path actions, presentation, both menus, cinematic start, recording cancellation and replay/camera speed. Changes persist and are shared. Clear a field to unbind; duplicate assignments are rejected. Camera Up and Start Ready Cinematic may share Space because the ready-cinematic gate owns that contextual action. Mouse look, FOV wheel gestures and standard text-editing keys are not keyboard shortcuts.

The effects are first-party, not the external ReShade runtime. As checked September 9, 2026, [ReShade's upstream compatibility list](https://raw.githubusercontent.com/crosire/reshade-shaders/list/Compatibility.ini) marks Deadlock and CS2 with `Banned=1`; no supported ready-made integration was established. This flag is not a claim that an offline integration is technically impossible. The current effects implementation is retained.

Close Deadlock and the launcher before replacing the package: the revised launcher and native DLL use protocol 26 and must be updated together.

**Save look** updates an opened user preset; factory looks prompt for a user copy. **Save As / Duplicate**, **Rename look**, **Open / Import look**, and **Export look** manage portable JSON presets. An asterisk marks unsaved edits. Current intended settings also persist with the launcher. Presets include embedded LUT samples, not machine-specific file paths. Factory values are authored starting points; they have not been visually tuned or accepted against live Deadlock scenes.

The first-party D3D11 processing covers SDR post-tonemap grading, source-colored bloom, sharpening, vignette, deterministic grain, and trilinear 3D LUTs. `.cube` support is deliberately bounded: size 2-33, exact size-cubed RGB rows (red changes fastest), optional unit `DOMAIN_MIN/MAX`, finite values in [0,1], comments/whitespace, and a 4 MiB file limit. Unsupported domains/1D LUTs are rejected with the previous look preserved. It cannot recover scene-linear HDR highlights. Depth effects are unavailable until shader-readable depth and projection calibration are validated.

Look edits lock during a take. Beauty processing precedes MVM editor UI, raw depth branches separately, and Green Screen bypasses the creative look. Existing Clean Footage still controls the game's own HUD. Automated model/GPU tests are distinct from live replay, visual quality, export, and hardware performance acceptance; consult the implementation verification record before treating those as verified.

## Status

Still rough in places. Built-in audio and green-screen recording are experimental. Camera/UI recovery and blue character tint when pausing during slides are known issues.

[Report a bug](https://github.com/m4rc3lsowhat/Deadlock-MVM/issues) · [Releases](https://github.com/m4rc3lsowhat/Deadlock-MVM/releases) · [Build instructions](BUILDING.md)

Uses Dear ImGui and libgmavi; see [third-party notices](THIRD_PARTY_NOTICES.md). Not affiliated with Valve.

### Keyboard and effects controls

Open **Advanced > Open keyboard + mouse** in the launcher. Select an action and click a key or mouse button; highlighted keys show existing assignments on hover. Modifier checkboxes create chords. Conflicts and unsupported mouse bindings are rejected. The only in-game editor is **ReShade > Keybinds**, which retains the compact list: click a binding and press the new input, or Clear to unbind. Both editors save the same settings.

The main **Tab** menu starts centered and can be moved by dragging its title bar; its position is retained while that UI context remains alive. **CapsLock** opens the separate top-right effects panel by default. Disabled effects have no parameter section. The layout follows ReShade's Home workflow, but these are MVM's built-in effects, not the external ReShade runtime or arbitrary `.fx` support.
