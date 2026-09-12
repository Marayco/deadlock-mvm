# In-house Reshade implementation and evidence

Starting checkout: clean `main`, `58d80ba4f0aa0b17e7f333e4c62aa93943bfaca4`.
No reset, branch change, commit, or push. Existing published `release/` preserved.
This record distinguishes source, isolated rendering, packaging, and game evidence.

UI follow-up: the latest package uses the supplied ReShade reference's compact
charcoal/blue skin and monospace type in the right-side inspector. Home contains
a preset selector, Search / Active to top / Collapse all, an upper effect checklist,
and a separate lower parameter pane. Effect rows toggle real parameters and jump
to their settings; individual scalar effects retain their previous strengths when
re-enabled during the session. Record, Passes, Statistics and About have working
content. The reference's external shader compiler/reload controls are not present
because this renderer ships embedded native shaders. Native build, existing CTest
3/3 and publish passed; the new layout has not been visually compared in-game.
Runtime screenshots below document an earlier layout.

## Architecture and authority

- WPF Launcher discovers Steam/Deadlock/replays, supplies the existing insecure
  local-replay launch flags, and hides its window while retaining its host.
- `SmvmHostCoordinator` owns action serialization and replay-session leases.
  `AppSettings.SmvmLook` owns intended look settings. File dialogs and bounded
  parsing run in the host, never Present. Actions recheck their lease and take
  state after asynchronous work. Existing camera/transport ownership is retained.
- Version 25 PID-scoped pipe protocol carries snapshot v14 (1336 bytes), including
  the packed 140-byte look, display name and dirty flag. LUTs travel separately,
  bounded to 33 cubed RGB floats, and only when their revision changes. The
  expanded message bound does not expand the 128-keyframe Campath limit.
- `replay_camera.cpp` receives/validates LUT payloads. The overlay's existing
  maintenance thread prepares immutable GPU LUTs and embedded shaders, serialized
  against rendering with the existing render guard. No separate host or renderer.
- `look_pipeline` owns GPU effects and size resources. It holds no persistent
  backbuffer references. One build rule compiles project-authored shaders with
  FXC `/WX`; their bytes are embedded in the DLL. No external ReShade dependency.
- Present applies existing Fog, then Reshade, then the production movie writer,
  then temporary comparison and editor overlays. Chroma bypasses Reshade when
  either physical preview or active capture says Chroma. Raw depth branches from
  the existing DSV path. Game HUD suppression still belongs to the existing host
  profile: drawing effects before the editor does not remove a preexisting HUD.
- `LookTakeState` freezes settings from arm through the complete compositing
  transaction, including interpass seeks; a replacement replay retires the old
  generation. The host also locks edits. Native capture manifests record the look.

## Findings and repairs

| Evidence / confidence | Consequence | Repair and coverage |
|---|---|---|
| Verified source defect: ResizeBuffers forwarded when render ownership was busy, and unlocked before calling original | Outstanding overlay references/racing Present could invalidate resize | Refuse contended owned resize recoverably and retain ownership through forwarding; release size resources first. Actual resize recovery still needs game testing. |
| Verified source defect: Fog/UI saved shaders without class instances and inherited GS/HS/DS | Restored game shader could be disabled or overlay draws transformed/suppressed | Preserve instances and affected output/predicate state; clear unused stages for own draws. GPU harness checks state restoration. |
| Verified API failure mechanism: false D3D predication suppresses copies and draws | Stale freshness buffers or capture frames despite successful API submission | Explicit scoped predicate bypass and restoration in effects, copies and production capture; false-predicate WARP regression. |
| Verified source defect: Present TEST probes entered rendering/capture | Occlusion checks could count as movie frames | Forward probes without side effects. |
| Verified new-feature integration hazard: fingerprint sampled graded pixels | Grain could make duplicates appear unique | Active Beauty samples bounded pre-effect color strips before existing readback, combines with independent raw depth fingerprint. Actual production TGA/PFM harness proves suppression and changed-world capture. |
| Verified live UI defect: original fixed Look child disabled all scrolling | New effects clipped and unreachable | Sibling Fog/Reshade tabs, scrollable child, collapsed preset management. |
| Verified CI gap: solution contains no test project; dotnet test silently runs none | Green CI did not imply managed tests ran | Explicit tracked `ReshadeVerify` runner in CI; preserve ignored local xUnit suite. |
| Verified verification-tool defect: RESOLVE compared hardcoded historical RVAs | Valid installed signatures falsely failed | Use actual resolver success, report relocated addresses as on-disk evidence only. |
| Verified source defect: device removal/reset was forwarded without retiring stale resources | Failed captures and input ownership could remain active | Present latches failure; maintenance aborts the writer as failed, restores input/UI and attempts one bounded cleanup. Only a distinct healthy device can reinitialize. Production writer fault injection passes; real driver reset and replacement-device recovery remain unverified. |
| Verified new-feature transaction hazards: pending LUT metadata and preset dialog destination | A take could record an old LUT hash, or a stale dialog could change the next save destination | New capture startup waits for the intended LUT; continuation requires matching name and directory. Preset destination commits only after lease/take rechecks. |
| Strongly supported residual risk: pipe overlapped reads/writes and FlushFileBuffers can wait for a stalled connected peer | Recovery can stall | Not reproduced or broadly rewritten here; idle reconnect behavior deliberately preserved. |

## Effects and color contract

Supported: D3D11 single-sample, one-level/one-slice RGBA/BGRA 8-bit UNORM or
SRGB backbuffers. Unsupported formats and missing LUTs retain source and report
the failed capability. Input is treated as post-tonemap SDR display color, not
scene-linear HDR. Explicit sRGB decode/encode avoids accidental double transfer
conversion. WARP ramps verify all four formats to one byte with an identity LUT.

Order: decode; bounded-neighborhood sharpening; source-color bloom; exposure and
RGB white-balance gains; lift/gamma/gain; shadow/highlight weighting; contrast
about linear 0.18; saturation/vibrance; encode/clamp; LUT; vignette; grain; overall
strength mix. Exposure cannot recover clipped engine highlights. Temperature/tint
are bounded relative white-balance gains, not a calibrated Kelvin control.
Highlight/shadow adjustments are tonal shaping, not physical relighting.

Bloom uses a threshold with soft knee, four-tap bright extraction and separable
Gaussian filtering in FP16. Low uses quarter resolution, Medium half resolution,
High half resolution with two blur iterations. Radius affects real sampling.
Sharpening limits each neighbor residual to prevent severe halos. Vignette and
fine grain default off. Grain uses a persisted seed and accepted capture frame
index; preview uses replay tick so a pause holds the noise field.

Neutral/master-off/zero-strength return without effect draws or source copies.
On leaving an active effect there can be one recovery boundary. While enabled,
pre-Fog/raw and final-presented GPU caches prevent recursive grading: when the
rendered-camera sequence repeats (or is unavailable), a GPU comparison detects
whether the complete source is unchanged; GPU selection restores the original
only for an identical presented image. World changes with the same camera remain
fresh. No CPU/GPU fence or full-frame CPU processing is used for preview.

The color-LUT subset is `.cube` 3D size 2–33, unit DOMAIN_MIN/MAX, finite RGB
entries [0,1], red-fastest ordering, trilinear interpolation in display SDR.
Comments and whitespace are accepted; 1D, shaper combinations, nonunit domains,
wrong counts, excess size and malformed input are rejected. 4 MiB file bound.
Presets embed the LUT payload for portability and carry its SHA-256 identity.
Saves use a same-directory temporary file and atomic replacement. Schema 1 is
accepted; unknown future schemas fail explicitly. Existing settings without a
look migrate to neutral. Factory values are authored starting points and require
scene-specific visual tuning.

DoF/AO are unavailable, with explanations instead of inactive sliders. The
existing observer retains a full-resolution DSV for Fog/capture and copies depth
to CPU staging, but has no calibrated projection matrix/near/far or per-frame
sampling freshness contract. Its four-unit reversed-Z Fog approximation is not
enough for reliable focus distance or reconstructed normals. No new depth lease
is acquired for these color effects.

## Verification commands and baseline

All commands run from the repository root; use Visual Studio's bundled CTest
when `ctest` is not on PATH.

| Command | Baseline / implementation result |
|---|---|
| `powershell -NoProfile -ExecutionPolicy Bypass -File native/build-native.ps1 -Configuration Release` | Baseline and implementation exit 0; strict `/W4 /WX` and shader `/WX` |
| `ctest --test-dir native/build -C Release --output-on-failure` | Baseline 1/1; implementation 3/3 |
| `dotnet build DeadlockMVM.slnx -c Release` | Exit 0, zero warnings/errors |
| `dotnet build LiveVerify/LiveVerify.csproj -c Release` | Exit 0 |
| `dotnet test tests/DeadlockMVM.Core.Tests/DeadlockMVM.Core.Tests.csproj -c Release` | Existing ignored suite 560/560 baseline and after protocol-expectation update |
| `dotnet run --project ReshadeVerify/ReshadeVerify.csproj -c Release` | 24 explicit model/protocol/LUT/preset checks |
| `dotnet publish src/DeadlockMVM.Launcher/DeadlockMVM.Launcher.csproj -c Release -r win-x64 --self-contained true -o .local/reshade-test` | Separate executable test package; original release preserved |

WARP covers neutral exact bypass, known exposure transform, RGBA/BGRA/SRGB color
ramps, identity and invalid LUT preservation, bloom threshold/spread, deterministic
grain, repeated-present recovery, new world content under the same camera,
pipeline bindings/predication, and resource recreation. Debug runtime reports
zero graphics warnings/errors. A second harness uses the actual production
writer: TGA exposure is baked in, raw D32 PFM values remain byte-identical, grain
cannot defeat cadence suppression, and changed world color remains captured.
These are synthetic exports, not Deadlock exports or hardware performance proof.

Installed client and engine compatibility tests pass; LiveVerify RESOLVE reports
all seven signatures resolved in the installed image. Those checks inspect DLLs
on disk, not game execution.

## Runtime evidence

Live test notes and artifact paths are updated after the corresponding checks.
Hardware observed: NVIDIA RTX 5060, driver 32.0.16.1088. Replay
`75438101-6448.dem`; separate `.local/reshade-*` builds; owner settings and selected
Campath backed up under `.local/reshade-evidence` before testing.

First session: local replay loads; native protocol 25 connects; Tab opens/closes
Movie Setup; N pauses; F2 acknowledges Free Camera; F9 restores game HUD/input;
normal game-menu exit returns the launcher. Initial viewport 1600x900. The
clipped Reshade layout found here was fixed before the next test build. A brief
automated movement key did not establish a visibly measurable camera move.

Second session: 1920x1080 game and capture viewport. Fog and Reshade appear as
sibling subtabs and all effect groups are reachable by scrolling. Warm Film
visibly changes the paused outdoor image at tick 14; disabling it restores the
matching source image. Editor labels remain ungraded. Bloom intensity 0.816 and
threshold 0.235 visibly broaden the scene lights. Both sliders update the actual
image. Paused mouse-look and one Mouse3 Campath placement were observed; the
host records the keyframe at tick 14. Timeline numeric entry and a physical take
have not yet been verified. Computer control was paused after the tool reported
new user input and Deadlock lost focus.

Evidence (ignored, local): `.local/reshade-evidence/live-warm-film.png`,
`live-bypass.png`, `live-bloom.png`, and `live-bloom-timing.png`. Warm Film's
128-sample effect-only GPU median/p95 was 0.10/0.10 ms in the saved observation.
Warm Film plus bloom reported 0.14/0.27 ms; a later window reported 0.14/0.30 ms.
Nominal effect texture allocation was 55.4 MiB. These are short paused-scene
samples, not a full-frame budget, long-session resource audit, or export speed.

GPU timing is a four-slot nonblocking timestamp ring (DONOTFLUSH), rolling last
128 completed samples, reporting median/p95. It measures effect draws only,
excluding freshness recovery, capture readback, game rendering and writer time.
Reported texture bytes are a nominal allocation estimate, not process memory.
No 1–2 ms budget or hardware performance claim is inferred from WARP.

Final source package: `.local/reshade-final/DeadlockMVM.Launcher.exe`.
Publish exited 0; all nine required package artifacts, version metadata and native
DLL equality with build output passed. Shaders are embedded. The live session
used `.local/reshade-test`; final device-loss, preset-dialog lease and bypass
recovery fixes were built/tested afterward and have not been loaded into that
running game. Exact native hashes are in
`.local/reshade-evidence/build-evidence.json`; bounded live logs are in
`live-session.log` beside it.

## Acceptance status and recovery

| Area | Status |
|---|---|
| GPU color, LUT, bloom, sharpening, vignette, grain | Implemented; shader fixtures passed. Warm Film and bloom visibly verified in one outdoor replay scene. Other groups and factory looks are not individually visually accepted. |
| Fog/Reshade UI | Correct sibling location and scrolling verified live. Combined Fog/Reshade visual acceptance remains unverified. |
| Presets, persistence, validation, reset | Implemented; 24 managed checks passed. Factory selection and master bypass verified live. Dialog save/import/restart and held comparison not live-verified. |
| Beauty/raw depth/chroma isolation | Production writer fixture proves baked TGA and identical raw PFM; chroma policy tested. No physical Deadlock export or chroma footage verified. |
| Replay/input/Campath | Cold load, pause, Free Camera acknowledgement, mouse-look, one node, menu toggle, F9 restoration and first-session clean exit observed. Movement translation, FOV/roll edits, successful seek, full path playback and take recovery remain unverified. |
| Resources/failure handling | D3D state/freshness/recreation and capture-abort fixtures passed. Actual resize/fullscreen/replay replacement/device replacement and long-session resource stability remain unverified. |
| High-FPS/audio/long take | Not verified in this implementation's real replay session. Existing automated capture tests do not substitute for this acceptance. |
| DoF/AO | Unavailable: no trustworthy shader-readable, calibrated and frame-associated depth contract. |

The outstanding live matrix is blocked on reliable exclusive computer control:
the automation reported new input and focus/coordinate changes during timeline
testing. No completed take is claimed. The smallest next acceptance step is a
short three-node Beauty + raw-depth take from the final package, followed by the
existing 300 FPS workflow and matching bypass export. Dark/interior and moving
camera visual comparisons are still needed; the feature is not fully accepted.

Use Tab → Look → Reshade. Choose a factory starting look, open an effect group,
then edit its slider/numeric field; right-click a parameter to reset it. Preset
management offers Save, Save As/Duplicate, Rename and Open/Import/Export. LUT
loading is inside LUT. Hold before/after compares the preview; Enable Reshade
bypasses it, and Reset Reshade returns neutral independently of Fog. Take settings
freeze the look while armed/recording; Beauty receives it, raw depth/chroma do not.

No repository history or original `release/` package was changed. All named
Campath files match the pre-test copies. The original recovery draft was restored
byte-for-byte; the single test node is preserved as `live-test-draft.campath.json`
in the evidence folder. Original and post-test settings are retained there too.
The running test host still has test settings in memory (1080p launch arguments,
Warm Film plus bloom); avoid replacing its settings file while it may save.
After closing the test host, `settings-before-live.json` can restore the exact
pre-test configuration. Master-off or Neutral provides the normal safe bypass;
device-loss cleanup failure explicitly requires a Deadlock restart.

## API references

- [ResizeBuffers direct/indirect reference rules](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-resizebuffers)
- [D3D11 sRGB/linear conversions](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/converting-data-color-space)
- [PSGetShader ownership](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-psgetshader)
- [PSSetShader class-instance requirements](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-pssetshader)
- [OM RTV/UAV slot and counter preservation](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-omsetrendertargetsandunorderedaccessviews)
- [Nonblocking query retrieval](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-getdata)
- [CopyResource format compatibility](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-copyresource)
