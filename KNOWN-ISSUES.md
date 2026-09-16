# Known issues

A register of concrete defects found by reading the code, the evidence for
each one, and whether it has been fixed. "Verified" means the claim was checked
against the source or a test in this repository, not inferred from a report.

Nothing here is a live-game result. The native suites, CTest and the managed
suite run headlessly; they prove the policy and wire behaviour, not that a real
Deadlock replay renders or records correctly.

## Fixed

### 1. An open menu leaked pointer messages to the game

`native/DeadlockMVM.Native/smvm_overlay.cpp`

`camera_input_takeover` is defined as `has_snapshot && !menu_open && ...`, so it
is false whenever the menu is open. Two suppression checks were written against
that flag alone:

- `WM_MOUSEHWHEEL` was consumed only under `camera_input_takeover`.
- `WM_LBUTTONDBLCLK` / `WM_RBUTTONDBLCLK` / `WM_MBUTTONDBLCLK` /
  `WM_XBUTTONDBLCLK` were consumed only under
  `ShouldSuppressGameplayInput(camera_input_takeover, false, false)`.

Everything else in that procedure is gated on `menu_open` (move, button
transitions, vertical wheel), so these were the only two families that fell
through to `CallWindowProcW` while the user considered the menu modal. A
double-click inside the menu reached Deadlock as a fire action, and a tilt-wheel
gesture reached its weapon/zoom bindings.

Fixed by `deadlock_mvm::OwnsMenuPointerMessages(menu_open, camera_input_takeover)`
in `menu_pointer_feed_policy.hpp`, which both sites now use. Covered by a new
case in `DeadlockMVM.Native.Tests`.

### 2. "Exit Deadlock" fired on a single click

`native/DeadlockMVM.Native/smvm_ui.cpp`

A full-width `ImGui::Button("Exit Deadlock")` sat directly under the About tab's
descriptive text and queued `exit_deadlock` immediately, force-killing the game
process with no confirmation and no undo.

It now goes through the existing destructive-action confirmation modal
(`SmvmConfirmAction::exit_deadlock`), renders as a danger button, and states that
an armed or in-progress recording is lost. The confirmation modal's id is now a
constant rather than the title, so switching actions cannot leave a stale modal
open.

### 3. The AVI writer narrowed the take path through the ANSI code page

`native/DeadlockMVM.Native/world_depth_capture.cpp`, `EnsureAvi`

The AVI, TGA, PFM and MP4 writers all use the wide `std::filesystem::path`, but
libgmavi's `gmav_open` only accepts `const char*`, and `EnsureAvi` passed
`path.string()` — a lossy wide-to-ANSI conversion that substitutes `?` for
characters the active code page cannot represent.

On a capture root containing such characters, `gmav_open` created a *different*
file than the one `FinishAndPublishAvi` later renamed (that rename uses the wide
path). The rename failed, the whole take was reported failed, and a stray,
mis-named AVI stayed on disk. The TGA and PFM artifacts of the same take were
fine.

`EnsureAvi` now round-trips the converted path and refuses the pass when the
conversion is lossy, so the take fails at frame 0 with a truthful reason instead
of failing at finalization for the wrong one. This is a fail-closed fix: the AVI
pass still cannot be written to a non-ANSI-representable directory, because
libgmavi has no wide-character entry point.

### 4. The WAV scanners trusted the declared `data` chunk size

`native/DeadlockMVM.Native/engine_movie_audio.cpp`

`WaveDataChunkBytes` and `ReadWaveDataBytes` both returned the size field from
the `data` chunk header without checking that many bytes actually exist. A
truncated or lying header — exactly the shape of Deadlock's 44-byte no-sample
output — would report real samples and set `file_available` true. The fix bounds
the declared size by the bytes actually present. Covered by a new truncated-WAV
case in `DeadlockMVM.CaptureLook.Tests`.

### 5. A failed `Mp4Encoder::Open` disabled the encoder permanently

`native/DeadlockMVM.Native/mp4_encoder.cpp`

`impl_` was assigned before any of the failure returns and never reset, and
`Open` rejects a non-null `impl_`. One failed open — for example on a machine
without an H.264 MFT — therefore failed every later open silently for the rest
of the writer thread's life. Media Foundation also creates the output file as
soon as the sink writer is constructed, and no failure path removed it, so a
stray `*.partial.mp4` was left beside the take.

Every failure path now tears the attempt down (finalize/release the sink writer,
`MFShutdown`, `CoUninitialize`), removes the file Media Foundation may have
created, and restores `impl_` to null so the encoder is exactly as usable as it
was before the call.

### 6. The depth SRV cache ignored the resolved view format

`native/DeadlockMVM.Native/world_depth_capture.cpp`

`AcquireObservedWorldDepthShaderResourceView` cached a shader resource view keyed
on the resource pointer alone, even though it computed and stored
`depth_srv_format` next to it. The same resource bound through a depth view of a
different format would return the stale SRV and sample the depth with the wrong
interpretation. The stored format is now part of the cache key.

## Open

### A. Finalization joins the writer thread with no bound — HIGH

`native/DeadlockMVM.Native/world_depth_capture.cpp:1650`, `StopSession`

```cpp
if (state.writer.joinable())
    state.writer.join();
```

`StopSession` is reached from the D3D11 `Present` hook (`SyncMovieCapture`,
`AbortMovieCaptureForDeviceFailure`, `ShutdownWorldDepthCapture`), so this join
runs on the game's render thread. The writer can be blocked indefinitely inside
`gmav_add` / `gmav_finish` / a file write on a wedged or removed capture volume,
and nothing interrupts it — `writer_stop` is only observed by the queue-wait
predicate, not by an in-flight write.

The queue-space wait was deliberately bounded
(`kMovieCaptureQueueWaitBudgetMilliseconds`, 15 s) *because* the writer can block
on a saturated disk, but the same hazard reappears at finalization, where the
take is stopped or reported failed. The exposure is bounded in practice by the
8-frame queue ring, but not by anything else.

Not changed. A bounded join is not a local edit: `StartSession` assigns to
`state.writer`, and assigning over a still-joinable `std::thread` calls
`std::terminate`. A correct fix needs a writer-exit latch plus a "reap pending"
gate that refuses a new take until the previous writer is reaped — a
restructuring with more regression risk than the hang it removes. Recommended
shape if it is picked up:

1. Add `std::atomic<bool> writer_exited` and a `condition_variable`.
2. Have the writer set and notify it as its last action after leaving the loop.
3. In `StopSession`, `wait_for(budget)` on that predicate; `join()` only when it
   fired.
4. On timeout, skip the queue/take-metadata reset, mark the take failed, and make
   `StartSession` refuse until the writer is reaped.

### B. Green Screen (Chroma) still fails validation

Recorded in `PROJECT_MEMORY.md` across several takes: `COMPOSITING_TAKE.txt`
reports `FAILED - GREEN SCREEN PLATE IS STATIC`, with `Green Screen validation:
FAILED - no key background was produced` and `0 background px` against
hundreds of millions of subject pixels. The manifest now names which depth
condition rejected the plate (`no_far_plane_samples`, `whole_frame_is_far`,
`depth_missing`, `far_plane_present`) and the observed depth range, but the
underlying keying is not producing a usable matte. Because the plate is
synchronized with the World pass, an unusable Chroma plate costs a second full
replay of the take.

### C. Recorded audio is empty

`world.wav` is consistently a 44-byte header with no samples, and the manifest
now reports `movie audio output has no samples` rather than claiming a WAV. The
bridge to Deadlock's internal synchronized movie-audio sink resolves and
invokes without error; no samples reach the file.

### D. Capture cadence repeats frames

Several takes report a cadence warning with dozens to hundreds of repeated
camera-sequence Presents and repeated visual frames (one audited take had 233
exact-duplicate Beauty frames, longest run 15). The repeats are preserved
deliberately — suppressing them shortened the AVI relative to the recorded tick
span — but HLAE-grade motion cadence is not achieved. `host_framerate` fixes the
sampling cadence; it does not make the engine produce a fresh image for every
sample.

### E. Uncompressed AVI throughput

Every pass writes uncompressed 24-bit BGR AVI: 6,220,800 bytes per 1920x1080
frame, about 466 MB/s at 75 FPS against a capture drive measured at roughly
150-180 MB/s. The playable H.264 MP4 preview was added so takes are watchable,
but the source AVI still cannot keep up, which is where the queue backpressure,
the wait budget and finding A all originate.

### F. Renderer crash reproduced by another project

Both this project and `cravvnn/deadlock-dolly` independently traced a Deadlock
crash to Source2's pending vertex-buffer retirement list overflowing its 32,767
entry limit (`CVertexBufferDx11`). This project mitigates it by omitting moving
campath geometry during seek frames instead of feeding the registry at uncapped
Present rate. Dolly's September 2026 dumps point at particle/material
constant-buffer allocation after its camera override and are, in its own words,
unresolved. Neither project has a confirmed engine-side fix.

### G. Presentation recovery gaps

`README.md` lists these as known and they are unchanged: camera/UI recovery after
a faulted transition, and a blue character tint when the replay is paused during
a slide.

### H. Dead UI code and a missing mouse close control

`smvm_ui.cpp`

- `DrawShell` (the branded "restart shell" with the drag handle and the only
  mouse-reachable close button) is defined but never called from `DrawFrame`.
  It reads as the owner's in-progress UI restart, so it was left in place.
- `free_camera_activation_*` feedback is only read inside `DrawCameraPage`,
  which is `[[maybe_unused]]`; the "STARTING" pill and the "Free camera could
  not start" banner are therefore unreachable.
- `SmvmUiState::settings_section` is never read.
- The live surfaces pass a null `p_open`, so no live window has a close control.
  This is deliberate as of the 2026-09-11 change (menu closes via the Tab/CapsLock
  binding and Escape), but it means the dead `DrawShell` is the only code path
  that ever had one.

### I. `CollapsingHeader` and `BeginSection` share a title, and therefore an id

`smvm_ui.cpp` — `CollapsingHeader("Path Motion")` immediately wrapping
`smvm_theme::BeginSection("Path Motion")`, and the same for "Start Over".

`BeginSection` opens a child window named by its title, and `CollapsingHeader`
derives its state key from its label, in the same window scope. The nesting is
also redundant (a collapsing header containing a single collapsing section).
No reproducible misbehaviour was demonstrated, so this is recorded rather than
changed — but it is the shape of the previously fixed "conflicting ID" class of
bug and an `ImGui::PushID` or distinct labels would remove the ambiguity.

### J. Minor arithmetic and lifecycle notes

- `movie_recording_progress.hpp`: `end_tick - start_tick` and
  `current_tick - start_tick` are signed subtractions that can overflow for
  extreme ticks. Not reachable with real demo ticks. Cosmetic today.
- `smvm_ui.cpp` `DrawCampathPage` / `DrawStatusHud` use
  `path_header->keyframe_count` unclamped, unlike the three other consumers in
  the same file which `std::min` it against `kMaxCampathKeyframes`. This is safe
  as written — `AtomicCampath::Copy` refuses a count above capacity and above
  `kMaxCampathKeyframes`, and the wire payload is length-validated against the
  declared count — so it is a consistency note, not a live out-of-bounds read.
- `Mp4Encoder` has no path back to `Open` after a successful `Close`, since only
  the destructor clears `impl_`. Harmless today: one encoder instance is
  constructed per writer thread.

## Comparison with `cravvnn/deadlock-dolly`

Reviewed 2026-09-16 at `main` (0.5.14 alpha). It is a camera-path editor for
local Deadlock replays with a similar shape: capture the free camera, shape a
path, play it back, record. Shared features and what the other project does
better on them:

| Shared feature | Dolly | This project |
| --- | --- | --- |
| Video output | H.264/HEVC via hardware or software encoders, or lossless FFV1, 30-600 FPS | Uncompressed libgmavi AVI (about 6.2 MB per 1080p frame) plus a Media Foundation H.264 preview MP4 |
| Capture timing | Real-time **or** fixed-step, advancing the simulation one frame at a time so output is deterministic | `host_framerate` sampling; repeated Presents are recorded as-is (finding D) |
| Layer isolation | World, Players and Effects recorded separately; players/effects get a real alpha channel from black and white matte passes | World, Z-Depth and Green Screen; the Chroma plate is not yet usable (finding B) |
| Depth output | 10-bit ProRes `.mov` plus an optional float EXR sequence and a normalized preview video | Raw float PFM per frame plus an 8-bit depth-preview AVI |
| Fail-closed depth/layer takes | Refuses to write unpaired data when a frame has no verified scene sample | Writes partials and marks the pass incomplete in the manifest |
| Game-build compatibility | Hashes `client.dll` / `engine2.dll` / `tier0.dll` against a bundled manifest, refuses to inject an unrecognized build, has an AOB fallback and a profile generator | Pattern/RVA resolution with `LiveVerify` and installed-client gates via `DEADLOCK_MVM_TEST_CLIENT_DLL` |
| Depth of field | 14 cvar-driven controls including four-value range tracks, plus a separate Citadel DOF card | Three sliders (Focus / Defocus / Max blur) driven by the observed live depth surface |
| Camera guides | Numbered camera poses with the authored spline, near-plane clipped, hidden during playback / console / focus loss | Camera markers with connecting lines |
| Recorded (`tv_record`) demos | Reads packet framing, targets the next indexed packet when a shot starts between packets, reports the skipped fraction | Seeks require exact ticks |

Not shared, so out of scope for this pass: Dolly's `r_aspectratio` framing curve,
startup update check, diagnostics ZIP export, replay browser library, console
smoothing fallback, and its bundled ReShade runtime with published scene depth.

The one place this project is ahead: Dolly's recording is video-only with no
audio at all, and its own validation record states audio remains planned. This
project attempts an engine audio bridge, which currently produces an empty WAV
(finding C) rather than no WAV.

## How the register was verified

```
dotnet build DeadlockMVM.slnx -c Release
powershell -NoProfile -ExecutionPolicy Bypass -File native/build-native.ps1 -Configuration Release
dotnet test tests/DeadlockMVM.Core.Tests/DeadlockMVM.Core.Tests.csproj -c Release
ctest --test-dir native/build -C Release --output-on-failure
dotnet run --project ReshadeVerify/ReshadeVerify.csproj -c Release
dotnet run --project KeyboardVerify/KeyboardVerify.csproj -c Release
```

Baseline before the fixes above: solution build 0 warnings / 0 errors, managed
572/572, CTest 4/4, ReshadeVerify 51 checks, KeyboardVerify 36 actions.
