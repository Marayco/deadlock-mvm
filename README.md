# Deadlock MVM

Deadlock MVM (SMVM) v1.0.0 is a Windows replay movie-making tool for Deadlock. It combines a launcher and replay browser with an in-game Dear ImGui timeline, a replay-only free camera, and smooth multi-key Campaths.

V1.0 is the owner-accepted baseline. It starts launcher-opened demos paused, hides the normal game HUD, enters Free Camera automatically, protects tick seeks, and applies a reversible recording presentation profile. The accepted profile removes minion health bars and tower through-wall outlines while preventing the close-camera tower fade.

> [!WARNING]
> Use Deadlock MVM only with local replays and the launcher's `-insecure` mode. It loads `DeadlockMVM.Native.dll` into the Deadlock process and is intentionally gated away from normal live play. `F9` is the emergency **Exit + Restore** route.

## Requirements

- Windows 10 or Windows 11, x64
- Deadlock installed through Steam
- Microsoft [.NET 8 Desktop Runtime](https://dotnet.microsoft.com/download/dotnet/8.0), x64, for the framework-dependent package
- Latest supported Microsoft [Visual C++ v14 Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist), x64, for the native module (normally installed with Deadlock or Steam)
- A Direct3D 11 Deadlock client build compatible with the current native signatures
- The complete published folder; the EXE must remain beside its managed files and `DeadlockMVM.Native.dll`

The launcher detects Steam libraries automatically. A nonstandard installation can be selected manually from the launcher.

## Quick start

1. Copy a `.dem` file into `<Deadlock install>\game\citadel\replays`, or use **Import Demo**.
2. Run `release\DeadlockMVM.Launcher.exe` from the complete release folder.
3. Select the replay and click **Play Selected Replay**. The button remains locked as **Launching replay...** until Deadlock is observed or the bounded launch window expires.
4. Wait for the replay to load. SMVM pauses it, hides the Deadlock HUD, and acquires Free Camera automatically.
5. Compose the shot, place at least three Campaths with `Mouse3`, then choose **Play Cinematic** or press `F3`.
6. At Campath 1, press a fresh `Space` input when **SPACE TO START CINEMATIC** appears.
7. Press `F9` at any time to release camera/presentation ownership and restore Deadlock's normal UI state.

## Default controls

| Action | Default |
| --- | --- |
| Move | `W`, `A`, `S`, `D` |
| Move up / down | `Space` / `Left Ctrl` |
| Fast / precision movement | `Left Shift` / `Left Alt` |
| Look | Mouse |
| Change FOV | Mouse wheel or typed FOV field |
| Roll left / right / reset | `Q` / `E` / `R` |
| Open or close SMVM menu | `Tab` |
| Enter or retry Free Camera | `F2` |
| Deliberately exit Free Camera with the menu closed | `Escape` |
| Add or replace Campath | `Mouse3` |
| Delete selected Campath | `L` |
| Play cinematic from Campath 1 | `F3` |
| Play from current point | `F5` |
| Stop Campath playback | `F4` |
| Pause / resume replay | `N` |
| Step one tick backward / forward | `PageUp` / `PageDown` |
| Decrease / increase camera movement speed | `-` / `+` |
| Clean footage | `F10` |
| Cycle replay UI mode | `F8` |
| Emergency Exit + Restore | `F9` |

Camera settings and the bindings exposed under **Advanced** can be changed in the launcher. V1.0 does not ship a separate in-game settings page. `Space` continues to move the camera upward while composing; cinematic start accepts only a fresh press after the readiness prompt is armed.

## V1.0 capabilities

- Automatic replay discovery, import, selection, and protected single-instance launch
- Paused replay startup with automatic HUD suppression and Free Camera acquisition
- Raw-input Free Camera movement on paused render frames, with FOV and roll control
- Compact bottom replay timeline with exact tick input, scrubbing, stepping, and a clear top-left pause state
- Protected seeks that resume only for the skip, wait for authoritative landing, then pause and reacquire the camera
- Playback speed presets (`1/4x`, `1/2x`, `1x`, `2x`, `4x`) and custom 1%-1000% `host_timescale`
- Smooth HLAE-style whole-path Campaths with camera markers, connecting lines, first-camera readiness, undo/redo, and selected/all clearing
- Optional cinematic **Hide UI** behavior that hides editing surfaces only while the path is actually playing
- A reversible 20-command recording profile plus exact native owners for Deadlock HUD and presentation overlays, minion health particles, tower through-wall outlines, and tower near-camera fading
- Bounded installation retries and component-level native status for the health-bar, outline, and fade owners
- Transactional F9, host-loss, reconnect, failure, and unload restoration paths

## Data and diagnostics

Deadlock MVM stores user data without administrator privileges:

| Data | Location |
| --- | --- |
| Settings | `%LOCALAPPDATA%\DeadlockMVM\settings.json` |
| Campaths and draft recovery | `%LOCALAPPDATA%\DeadlockMVM\campaths` |
| Launcher log | `%LOCALAPPDATA%\DeadlockMVM\logs\launcher.log` |
| Deadlock console log | `<Deadlock install>\game\citadel\console.log` when `-condebug` is active |

Useful diagnostics include the launcher log's protocol/snapshot state and separate installed, observed, enforced, and retrying flags for each recording-presentation owner.

## Troubleshooting

- **Deadlock is not detected:** choose the game executable manually. The expected binary is normally `<Deadlock install>\game\bin\win64\project8.exe`.
- **No demos are listed:** verify the file is a `.dem` under `game\citadel\replays`, then click **Refresh**.
- **Free Camera did not enter:** wait for a visible replay scene and press `F2` once to retry. `F2` does not toggle the camera off.
- **A tick seek is still updating:** let the protected seek finish. It intentionally blocks conflicting camera/timeline actions until Deadlock reports the target or a bounded failure.
- **UI, x-ray, health bars, or fading return after a game update:** press `F9`, close Deadlock, preserve the logs, and revalidate the native signatures against the installed `client.dll` before using SMVM again.
- **The launcher appears missing while Deadlock runs:** it hides by default and restores when the game closes; this preference can be disabled.
- **Emergency recovery:** press `F9`. If the game is no longer responsive, close Deadlock; host-loss cleanup also applies the inverse presentation state.

## Documentation

- [User guide](docs/USER_GUIDE.md) — installation, controls, replay workflow,
  Campaths, presentation modes, reset, and portable uninstall
- [Building and verification](docs/BUILDING.md) — local/CI commands, exact-client
  gate, packaging, hashes, and evidence boundaries
- [Compatibility record](docs/COMPATIBILITY.md) — accepted client evidence and
  post-update revalidation checklist
- [Architecture](docs/ARCHITECTURE.md) — runtime topology, protocol, camera,
  Campaths, presentation owners, and restoration
- [Security and safety](docs/SECURITY.md) — replay-only scope, process access,
  fail-closed policy, recovery, and distribution boundary

## Build, test, and publish

Install Visual Studio 2022 with **Desktop development with C++**, the Windows
SDK, CMake, and the .NET 10 SDK. `global.json` requests SDK `10.0.301` with
latest-feature roll-forward; the `.slnx` format requires SDK 9.0.200 or newer.
This build-time SDK requirement is separate from the distributed app's x64
.NET 8 managed-runtime requirement. See Microsoft's
[`.slnx` compatibility note](https://learn.microsoft.com/en-us/dotnet/core/compatibility/sdk/10.0/dotnet-new-sln-slnx-default).
From the repository root:

```powershell
dotnet build DeadlockMVM.slnx -c Release

powershell -NoProfile -ExecutionPolicy Bypass `
    -File native\build-native.ps1 `
    -Configuration Release

$env:DEADLOCK_MVM_TEST_CLIENT_DLL = `
    '<Deadlock install>\game\citadel\bin\win64\client.dll'
native\build\DeadlockMVM.Native.Tests\Release\DeadlockMVM.Native.Tests.exe

$ctestCandidates = @(
    'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe',
    'C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe',
    'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
)
$ctest = $ctestCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $ctest) { $ctest = (Get-Command ctest -ErrorAction Stop).Source }
& $ctest --test-dir native\build -C Release --output-on-failure

dotnet build DeadlockMVM.slnx -c Release

dotnet publish `
    src\DeadlockMVM.Launcher\DeadlockMVM.Launcher.csproj `
    -c Release `
    -r win-x64 `
    --self-contained false `
    -o release
```

`DEADLOCK_MVM_TEST_CLIENT_DLL` is required for the installed-client signature and transactional patch/restore gate. Without it, the portable native policy tests still run, but installed-client validation is skipped. Build output (`release`, `native/build`, `bin`, and `obj`) is intentionally not source-controlled.

The Windows workflow in `.github/workflows/ci.yml` runs the managed suite,
strict native build, the portable native suite through CTest, solution build,
developer-tool builds, publish, and package-contract checks. CI intentionally has no Deadlock install:
it does not set `DEADLOCK_MVM_TEST_CLIENT_DLL`, validate a real `client.dll`, or
run a physical replay. A green workflow is therefore portable source/package
evidence, not installed-client or rendered-behavior proof.

## Architecture and safety boundaries

| Layer | Responsibility |
| --- | --- |
| `DeadlockMVM.Launcher` | WPF launcher, Steam/game detection, replay browser, process lifecycle, and managed SMVM coordination |
| `DeadlockMVM.Core` | settings, replay commands/state, VConsole transport, Campath documents, native protocol client, and policy models |
| `DeadlockMVM.Native` | replay-gated camera hook, raw input, D3D11 ImGui rendering, Campath evaluation, and reversible visual owners |
| Native and managed tests | protocol/layout checks, state-machine policy tests, replay/seek/timescale behavior, native hook resolution, and restoration |

Managed/native communication uses a typed, size-validated named-pipe protocol. Requests are scoped to the observed Deadlock process and active replay generation. Native signature scans require unique current-build matches and fail closed on ambiguity. Presentation changes are transactional and restored on normal exit, `F9`, host loss, or unload; no experimental near-plane or particle-stop mutation is retained.

## Known limitations

- Windows x64 and Direct3D 11 only
- Native signatures and exact Deadlock defaults must be re-audited after relevant game updates
- No native video capture, multipass render streams, or integrated export pipeline
- No Death Notices Only mode because an authoritative replay-event source has not been established
- Campaths do not yet provide arc-length speed, editable tangents, layered paths, or a graph editor
- The local V1.0 package is framework-dependent and unsigned; installer, code signing, clean-machine acceptance, and public release assets are separate work
- This repository currently has no root license file; do not assume redistribution rights
