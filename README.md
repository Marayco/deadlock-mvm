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

Close Deadlock and the launcher before replacing the package: the revised launcher and native DLL use protocol 26 and must be updated together.

## Status

Still rough in places. Built-in audio and green-screen recording are experimental. Camera/UI recovery and blue character tint when pausing during slides are known issues. See [KNOWN-ISSUES.md](KNOWN-ISSUES.md) for the reviewed register of defects, what is fixed, and what is still open.

[Report a bug](https://github.com/m4rc3lsowhat/Deadlock-MVM/issues) · [Releases](https://github.com/m4rc3lsowhat/Deadlock-MVM/releases) · [Build instructions](BUILDING.md)

Uses Dear ImGui and libgmavi; see [third-party notices](THIRD_PARTY_NOTICES.md). Not affiliated with Valve.

### Keyboard and effects controls

Open **Advanced > Open keyboard + mouse** in the launcher. Select an action and click a key or mouse button; highlighted keys show existing assignments on hover. Modifier checkboxes create chords. Conflicts and unsupported mouse bindings are rejected. The only in-game editor is **ReShade > Keybinds**, which retains the compact list: click a binding and press the new input, or Clear to unbind. Both editors save the same settings.

The main **Tab** menu starts centered and can be moved by dragging its title bar; its position is retained while that UI context remains alive. **CapsLock** opens the separate top-right effects panel by default. Disabled effects have no parameter section. The layout follows ReShade's Home workflow, but these are MVM's built-in effects, not the external ReShade runtime or arbitrary `.fx` support.
