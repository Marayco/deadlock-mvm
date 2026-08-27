# Deadlock MVM V1.0 User Guide

This guide covers the complete replay-to-cinematic workflow. Deadlock MVM is replay-only tooling; launch and use it with the default `-insecure` argument set.

## 1. Install and launch

The V1.0 package is framework-dependent. Install the x64 .NET 8 Desktop Runtime and latest supported x64 Microsoft Visual C++ v14 Redistributable, keep every file in the published folder together, and run `DeadlockMVM.Launcher.exe`. The Visual C++ runtime is normally already present with Deadlock or Steam. The launcher needs no administrator privileges for its own settings and logs. Windows may still deny native process access under a mismatched privilege level; run the launcher and Deadlock at the same level.

The launcher searches the Steam registry and all `libraryfolders.vdf` entries for `steamapps\common\Deadlock\game\bin\win64\project8.exe`. If detection fails, use **Browse** and select either the install folder or `project8.exe`/`deadlock.exe`.

The default movie-mode arguments are:

```text
-insecure -dev -console -condebug
```

Keep `-insecure`. Additional launch arguments can be appended in the launcher.

## 2. Add and select a replay

Deadlock replays live under:

```text
<Deadlock install>\game\citadel\replays
```

Use **Import Demo** to copy a `.dem` into that folder without overwriting an existing file, or place it there yourself and click **Refresh**. Select a replay in the list. **Use This Replay** persists the selection; **Play Selected Replay** launches it immediately.

While Steam is opening the game, the action reads **Launching replay...** and cannot be triggered again. The lock clears when the target Deadlock process is observed, launch fails, or the two-minute observation window expires.

## 3. Automatic replay setup

For a launcher-created replay, `+demo_pause` follows `+playdemo`. When a real scene and replay clock are available, the managed coordinator performs one protected startup transaction:

1. confirm the observed process and replay generation;
2. pause the replay;
3. apply the reversible recording-presentation profile;
4. hide Deadlock's Panorama HUD;
5. create the roaming-observer prerequisite if needed; and
6. acquire SMVM Free Camera.

The same bounded setup also covers a replay loaded after the launcher starts. Startup does not repeatedly replay the full visual profile on ordinary pause, seek, or menu edges.

## 4. Free Camera

Free Camera movement is evaluated on rendered frames, including while the simulation is paused.

| Action | Default |
| --- | --- |
| Forward, left, back, right | `W`, `A`, `S`, `D` |
| Up / down | `Space` / `Left Ctrl` |
| Fast / precision modifier | `Left Shift` / `Left Alt` |
| Look | Mouse |
| Roll left / right / reset | `Q` / `E` / `R` |
| FOV | Mouse wheel or typed field |
| Slow / speed camera movement | `-` / `+` |
| Enter or retry | `F2` |
| Normal closed-menu exit | `Escape` |

`F2` is intentionally one-way: it enters or retries camera acquisition and cannot toggle Free Camera off. `Tab` opens/closes the in-game editor and reacquires mouse ownership safely. Normal gameplay input is consumed while Free Camera owns the replay camera, but recovery controls remain available.

## 5. Timeline and replay transport

The bottom mini timeline shows the current and total tick, Campath marks, transport controls, and replay speed.

- Click or drag the scrubber to seek.
- Type an exact tick and submit it to seek precisely.
- `PageUp` and `PageDown` step backward/forward one tick.
- `N` requests the opposite explicit pause state.
- The top-left indicator reports **PAUSED**, **PLAYING**, or an in-progress transport state.

A protected seek temporarily resumes a paused engine if necessary, submits exactly one destination, waits for Deadlock to report real completion or an authoritative near-target tick, pauses again, synchronizes the roaming visibility origin, and reacquires Free Camera. Conflicting timeline and camera actions remain locked while **UPDATING TICKS** is active.

Replay speed uses `host_timescale`, not `demo_timescale`. Presets are `1/4x`, `1/2x`, `1x`, `2x`, and `4x`; custom input accepts 1%-1000%. A new replay resets the superseded `demo_timescale` route to 1 and starts at `host_timescale 1`.

## 6. Campaths

`Mouse3` captures the authoritative currently rendered camera and integer replay tick. If a Campath already exists at that tick, placement replaces it. The left mini menu lists keys in path order, and the 3D editor draws a camera at each key with lines connecting the evaluated path.

Useful controls:

| Action | Default |
| --- | --- |
| Add or replace key | `Mouse3` |
| Delete selected key | `L` |
| Undo / redo | `Ctrl+Z` / `Ctrl+Y` |
| Play from first key | `F3` |
| Play from current point | `F5` |
| Stop path | `F4` |

The menu also supports selecting a key, going to it through the protected seek path, clearing the selection, and clearing all keys with confirmation. Campaths remain editable while paused.

After at least three keys exist, **Play Cinematic** becomes available. It seeks to Campath 1, holds the composed camera, and displays **SPACE TO START CINEMATIC**. Release any previously held `Space`, then press it again to begin. The path uses whole-path cubic smoothing for position/FOV and continuous angle interpolation on Deadlock's fractional render clock.

When **Hide UI** is enabled, the timeline, Campath list, and editor guides hide only while cinematic playback is rolling and return when it stops.

## 7. Recording presentation and restoration

During replay presentation, SMVM applies a reversible 20-command console profile that suppresses the normal game HUD and targeted player, trooper/minion, and tower/objective recording overlays. Three exact native owners cover presentation paths that current Deadlock console controls do not fully remove:

- class-specific minion/creep health-particle predicates;
- tower/objective through-wall outline policies; and
- the live close-camera tower near-opacity value.

These owners install only after unique current-build signature/RTTI validation. Failed components retry independently at a bounded one-second cadence. They pass through outside SMVM presentation and restore the exact original pointers/value on exit.

Use `F10` for temporary clean footage. Use `F9` for the hard **Emergency Exit + Restore** route: it immediately requests normal Deadlock UI/presentation, invalidates stale camera work, and releases native ownership. Host loss, replay replacement, shutdown, and unload also run inverse cleanup.

## 8. Settings, files, and reset

```text
%LOCALAPPDATA%\DeadlockMVM\settings.json
%LOCALAPPDATA%\DeadlockMVM\campaths\
%LOCALAPPDATA%\DeadlockMVM\logs\launcher.log
```

To reset settings, close the launcher and rename `settings.json`; the next launch creates defaults. This does not delete saved Campaths. To uninstall a portable build, close Deadlock and the launcher, delete the application folder, then optionally remove `%LOCALAPPDATA%\DeadlockMVM` if saved settings, logs, and Campaths are no longer wanted.

## 9. What V1.0 does not include

V1.0 does not record or encode video/audio, expose multipass render streams, provide Death Notices Only, or include an installer/updater. Campaths do not yet have editable tangents, arc-length speed, layers, or a graph editor. See [COMPATIBILITY.md](COMPATIBILITY.md) before using a new Deadlock client build.
