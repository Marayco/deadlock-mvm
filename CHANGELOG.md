# Changelog

All notable product changes are documented here. Versions follow semantic versioning.

## [Unreleased]

### Game compatibility

- Re-validated every native game-binary dependency against the 2026-09-11
  Deadlock update (client 6689; `client.dll` 54,493,336 bytes,
  `TDS=0x6AA44B1C`). All camera-manager, local-pawn, camera-update,
  render-factory, movie-audio, creep-healthbar, and tower-outline patterns
  still resolve uniquely, and the encoded struct offsets (pawn handle
  `+0x6BC`, render factory `+0x1EDA8`/`+0xA8`, global-vars
  `+0x30/+0x44/+0x54`, entity stride `0x70`) are unchanged. No signature or
  offset source changes were required.
- Refreshed the documented resolver baseline (RVAs and build fingerprint) in
  `LiveVerify RESOLVE` and `tools/research/native_backend.md`. Runtime
  compatibility is decided by signature resolution, not these RVAs.

### Movie recording

- Added a live, depth-based **depth of field** to the in-house look pipeline.
  It is an entry in the effects list next to Fog/Color/Bloom/Sharpen/Vignette/
  Grain (CapsLock > Home); enabling it reveals Focus / Defocus / Max blur.
  It reuses the observed world-depth surface (now retained for the effect) and
  is applied to the live image and therefore the recorded World/Beauty pass.
  If the engine depth surface is not shader-readable the effect stays off
  instead of sampling color as depth, and it is held out of the Green Screen
  plate. Implemented as `LookDofParameters` + a fourth shader tap in
  `look_pipeline.hlsl`; verified by the WARP `DeadlockMVM.Look.Tests` DoF case.
- Depth of field now works when the engine depth is a typed surface (the common
  D32_FLOAT case): `AcquireObservedWorldDepthShaderResourceView` falls back to
  copying the depth into a typeless, shader-readable texture before building the
  SRV. The Look page shows **Depth available.** so the owner can confirm the
  effect has a depth source; verified by a new WARP capture test that acquires a
  sampleable view from a typed D32_FLOAT depth.
- Fixed depth of field being silently skipped when the Reshade look was neutral
  (the owner's case). The look pipeline's initialize/fetch-backbuffer gate only
  ran for a non-neutral `ShouldApplyBeautyLook` request, so a DoF-only request
  reached `Process` with a null backbuffer and never drew. The gate now also
  opens for an active DoF request, and the pass refuses to run without a real
  backbuffer.
- Fixed the recurring synchronized-take start abort, "Replay changed or did
  not confirm pause after landing at the Campath start tick". A Campath start
  now skips its one-tick preroll seek only when the authoritative transport is
  already paused at the boundary; a stale or genuinely playing state issues the
  real seek so Deadlock produces landing and pause acknowledgements. Previously
  a paused replay with a stale playing state accepted the boundary as landed,
  the redundant `demo_pause` printed no console line, and the take failed at
  the 2 s confirmation timeout while the replay resumed.
- An issued seek now records the authoritative position it started from and
  cannot land on that same pre-skip sample, even when the requested tick is
  within the landing tolerance. A one-tick movie preroll previously completed
  instantly and ran Free Roam recovery while Deadlock was still skipping, which
  failed the start as `ObserverNotRoaming` and left normal replay playing. A
  movie start also now requires the explicit `Demo Skipping finished`
  acknowledgement instead of a poll inside the tolerance window, and rejects a
  late completion line from the previous seek ("played perfectly when not
  recording" pointed at exactly this recording-only preroll path).
- Fixed the remaining zero-frame Green Screen lifecycle failure reproduced by
  the owner's `t2008-2112` and `t1721-1872` takes. The validated World D3D11
  depth surface now remains observed and retained throughout the synchronized
  World-to-Chroma batch, including finalization and the inter-pass seek. This
  lets blank-world preserve subjects while the native compositor fills untouched
  pixels green instead of timing out before frame 0. Campath playback still waits
  for both writer startup and physical visual-pass readiness.
- Native finalization now rejects zero-frame or explicitly incomplete visual
  passes instead of writing a misleading `Status: complete`. A failed Chroma
  startup also writes `COMPOSITING_TAKE.txt`, identifying the missing layer and
  preserving the completed World/Depth evidence.
- Preserved the capture timebase: every Present now reaches the writer while a
  take is active. Repeated cadence is still counted and warned about, but
  suppressing repeats removed real replay time under `host_framerate` and made
  the AVI shorter and faster than the recorded tick span (the `t1586-1645` take
  wrote 222 of 272 Presents: 0.74 s against 0.91 s of replay).
- Native audio finalization now walks RIFF chunks and rejects header-only WAV
  output, so Deadlock's 44-byte no-sample header reports `movie audio output has
  no samples` instead of `WAV present: yes` with no error.
- Bounded the synchronized Chroma pass by the World pass's last replay tick as
  well as its frame count, and reject a Green Screen plate whose sampled frames
  are more than half repeats. The `t1586-1645` chroma AVI was 221/222 identical
  frames and now fails validation as a static plate instead of passing.
- Split the compositing report into visual-layer and audio results. Missing
  Green Screen is now reported explicitly, while aligned World, Z-Depth, and
  Green Screen can be identified even when WAV remains empty.
- Kept an active Campath transaction authoritative through capture-induced
  VConsole silence. The validated native replay clock and exact replay-session
  lease now keep manual Free Camera input locked until telemetry recovers,
  instead of publishing `ReplayGateClosed` in the middle of an offline take.
- Made real Campath ownership loss fail closed: replay replacement, native
  replay-gate loss, or an authoritative replay end cancels manual camera intent
  and stops the current recording/pass. Compositing now ignores only a stale
  `Completed` event from the previous pass; errors are never treated as stale.
- Kept Escape/Stop Campath reachable during a transient VConsole reconnect by
  treating it as a presentation-replay inverse rather than a forward mutation.
- Removed the automatic Movie Setup popup at the cinematic Space gate. `Tab`
  is now the only way to open it, and its user-facing labels/help text are
  shorter: Record, World, Depth, Depth Video, and Green Screen.
- Made plain `Escape` an always-reachable recording interrupt. An armed take
  cancels before output; an active take pauses replay transport, stops Campath,
  drains/finalizes the current pass, and cancels the automatic Chroma replay
  without exiting Free Camera. The non-recording Escape behavior is unchanged.
- Added a persisted **Full HD - 1920x1080** output canvas independent from the
  Deadlock window. Color/Chroma uses bounded separable bilinear scaling;
  Z-Depth uses nearest-neighbor scaling to preserve discontinuities. The native
  writer reports source/output dimensions and absorbs conversion pressure
  without dropping frames.
- Reworked Compositing into one synchronized two-play transaction: Pass 1
  records World + Z-Depth + WAV, then DeadLockMVM seeks and replays the exact
  Campath for a no-duplicate-audio Chroma pass. Finished groups use
  `world.avi`, `zdepth.avi`, `chroma.avi`, `world.wav`, and a
  `COMPOSITING_TAKE.txt` frame/tick alignment report.
- Replaced the ambiguous recording panel with one compact three-page **Movie Setup**
  menu for Record, Passes, and Look.
- Made capture FPS a persisted 1-1000 numeric setting with common quick choices
  instead of a 600-FPS toggle, and added Edit Sequence, Fast AVI, Compositing,
  Custom, and dedicated Greenscreen profiles.
- Added validated TGA/WAV, direct uncompressed libgmavi AVI, Both, depth PFM,
  depth-preview AVI, and dedicated Free Camera greenscreen output under a persistent,
  user-selectable capture root.
- Replaced the ineffective far-depth key with a dedicated Free Camera plate:
  world geometry, sky, and viewmodel are hidden; a reversed-Z draw fills clear
  background pixels green; and the exact composited backbuffer is written to
  `_chroma.avi`. World and Chroma remain physically separate renders and are
  combined through the synchronized two-play transaction.
- Replaced the physically empty generic `startmovie`/MOD-staging route with a
  first-party 24-bit TGA writer and a unique, fail-closed bridge to Deadlock's
  internal synchronized movie-audio sink. WAV is written directly into the
  chosen take; audio resolver failure is visible while video continues. The
  native compatibility suite independently requires that signature to resolve
  exactly once in the installed `engine2.dll` image.
- Native finalization parses RIFF/WAVE chunks and rejects header-only or
  malformed audio. Its report includes channels, sample rate, bit depth, audio
  duration, TGA duration, selected cinematic speed, and A/V timing.
- Reworked native high-rate buffering around a strict 96 MiB payload budget
  (1-8 frames), removed redundant per-AVI frame seeks, replaced the depth
  preview's per-pixel general exponent with equivalent square roots, and added
  queue wait/readback/write telemetry plus an explicit cadence warning to each
  take manifest. Contiguous TGA frames now use one bulk payload write instead of
  one write per scanline. These changes target the measured periodic
  duplicate-frame runs without hiding them or allowing unbounded memory growth.
- Recorded owner acceptance of visible fog from the 300 FPS `t1682-1832` take;
  fog and the libgmavi multi-pass writer are now closed product items.
- Recorded owner acceptance of smooth 600 FPS FluxFrame playback and clean time
  remapping from `t1645-1738`. Its 868-frame Beauty stream had only four sampled
  visual repeats, closing the AVIDEMO/high-FPS task-list item while leaving the
  replacement WAV bridge as a focused runtime acceptance check.
- Scoped the primary writer interval to cinematic playback: Start now arms a
  take, the fresh Space boundary activates it, and completion/stop/error
  finalizes it automatically without recording seek/prompt frames.
- Made Movie Setup close terminal: a failed post-cinematic Free Camera pointer
  reacquire reports its typed status and waits for F2 instead of reopening the
  modal over the finished take.
- Made `Tab` an unconditional Movie Setup recovery route during a replay. The
  menu can render and receive input even after an accidental F8, Clean Footage,
  or stale owner transition has hidden the timeline, then reasserts SRC2MVM UI.
- Prevented empty-pass recordings, retained the last take folder after
  finalization, added replay/tick/FPS/timestamp output names, and added a
  current-resolution raw-AVI storage estimate.
- Kept the low-level pointer hook as startup/error fallback only. A healthy
  native game-window procedure now receives the ordinary press/release stream,
  holds capture outside the track, and drives archive-proven absolute-position
  `InvisibleButton` sliders; optimistic updates still coalesce at the host.
- Replaced the repeatedly disproven console/entity fog candidates with a
  first-party D3D11 world-depth compositor. It batches 64 reversed-Z opacity
  layers into one draw before Beauty capture, works independently of Deadlock
  post-processing, leaves raw depth unchanged, and still requires physical
  rendered acceptance on the owner replay.
- Removed the Camera tab and selected-player attachment/bone-offset feature;
  Campaths now always replay at their placed world-space coordinates.
- Armed takes now publish and confirm the native writer before replay resume and
  preserve the selected cinematic `host_timescale`; quarter/half-speed paths no
  longer become unwanted 1x clips.
- Added pre-overlay D3D11 color/depth capture, explicit depth/AVI/failure
  status, reusable buffers, memory-budgeted lossless back-pressure, and a per-take
  manifest.
- Added a non-burned-in completed/total/remaining tick banner, retained every
  offline Present, and decoupled Beauty AVI completion from partial depth.
- Replaced the earlier crashing immediate-context depth observer after finding
  its truncated Context4 shadow table and pre-drain original-pointer clear. The
  corrected observer is take-scoped, preserves the actual Context1-4 table size,
  calls the original first, and retains it until callbacks drain.
- Made AVI completion provable per pass: working files remain `.partial.avi`,
  incomplete output is named `_PARTIAL_<written>-of-<observed>.avi`, and the
  overlay/manifest report independent Beauty, PFM, depth-preview, and greenscreen
  counts. Depth-preview AVI now uses display gamma while PFM stays raw.
- Replaced all per-frame overlay and Dear ImGui `D3D11_MAP_WRITE_DISCARD`
  uploads with stable default buffers, content-aware upload reuse, and bounded
  UI generation. Seek/recording UI updates at 30 Hz, other UI at about 60 Hz,
  and seek frames omit moving campath geometry instead of feeding Deadlock's
  32,767-entry `CVertexBufferDx11` registry at uncapped Present rate.
- Audited the owner's later 903-frame all-pass take: World Depth is coherent,
  the experimental depth key is not a usable matte, and 233 consecutive Beauty
  frames are exact duplicates (longest run 15). Writer completion is proven,
  but HLAE-grade motion cadence is not.
- Audited the owner's 1491-frame `t2333-2492` all-pass take: all three 600 FPS
  AVIs and all PFM frames finalize, but the sampled depth key is byte-identical
  to Beauty, the audio folder is empty, and 291 repeated camera-sequence
  Presents remain. The libgmavi writer core is proven; useful greenscreen,
  A/V completion, and high-FPS cadence are not.
- Added a post-capture rule-of-thirds guide, typed `mvm_fog_custom` UI,
  Free Camera depth-key preview, and persistent movie setup.
- Added complete libgmavi attribution/package checks and hardened its cleanup,
  frame-count headers, validation, and DWORD scanline alignment.
- Advanced the wire contract to protocol v24 and snapshot v13 (1128 bytes).
  Chroma now receives the finalized World frame count, stops on that exact
  boundary, and records order-sensitive per-frame replay-tick and rendered-camera
  digests.
- Green Screen now uses Deadlock's blank-world path and removes particles,
  ropes, tracers, and decals before the native far-plane key fill. The take
  report rejects empty 44-byte WAV headers and timing-digest mismatches.
- Fixed recorded AVIs reporting **0 kbps** (and looking empty) in Windows and
  some editors. libgmavi filled `avih.maxBytesPerSec` with the raw byte rate
  (about 1.87 GB/s for 1080p at 300 FPS), which overflows the signed 32-bit
  `x8` math consumers use for the bit rate. The field is now capped at
  `0x0FFFFFFF` like reference muxers, and `avih.suggestedBufferSize` carries
  the aligned frame size. The CAMPATHS tab also shows the clip length for the
  keyframed tick span (`2 keyframes | clip 0.4 s`), so a short path is visible
  before recording. A sub-second path produces a sub-second AVI; Windows
  displays any sub-second length as `00:00:00` because it truncates to whole
  seconds, not because the frames are missing.
- Saved AVIs now declare the **cinematic playback rate instead of the raw
  sampling rate**. `host_framerate` fixes how many frames sample each game-time
  second, but the writer declared that same rate on the AVI, so a slowed-down
  preview was saved as a real-time clip: a 25-tick path at 300 FPS and 0.25x
  became a 0.42 s file that "ended nearly instantly". The writer now declares
  `capture_fps x cinematic_speed` (300 x 0.25 = 75 FPS), so the file lasts as
  long as the preview and plays in slow motion out of the box (same take:
  125 frames / 75 FPS = 1.67 s). The RECORD page shows the clip rate and speed
  (`75 FPS clip at 0.25x speed`), and `deadlockmvm_capture.txt` reports the
  sampling rate on its own line. Verified by a unit test over the rate math and
  a Windows property readback of a take copy with the new header.
- Every AVI-mode take now also publishes a small playable H.264 MP4
  (`world.mp4`) beside the uncompressed `world.avi`. The raw 1080p75 AVI needs
  about 466 MB/s and the capture drive (WD Blue 2 TB HDD) sustains roughly
  150-180 MB/s, so media players skipped or stalled and the take looked
  instantly over even though all frames were present. The preview uses the
  Windows Media Foundation encoder on the existing writer thread with the same
  frames and time base; a missing encoder or a failed encode never fails a
  take, and `deadlockmvm_capture.txt` reports `Playable MP4` plus its frame
  count. Verified by a WARP capture test that finalizes an AVI-mode take and
  validates the published MP4 and manifest, plus 640x360 and 1080p75 encoder
  evidence checked with ffprobe (`h264/yuv420p/75 fps`).
- Bounded the capture-queue wait so a stalled writer can no longer pin the
  render thread. The render thread previously blocked indefinitely for queue
  space, which is why the measured backpressure (`~59 s` total, `1.26 s` longest
  single wait on the owner's SATA take) appeared as game hitching for as long as
  the disk took. The wait now has a `kMovieCaptureQueueWaitBudgetMilliseconds`
  budget that is far above the slowest observed frame write; past it the take is
  finalized as failed with `Queue backpressure wait-budget failures` in the
  manifest instead of hanging the game.
- A failed Green Screen plate now names its own cause. `Green Screen validation`
  already reported `FAILED - no key background was produced`; the manifest adds
  `Green Screen failure reason` (one of `no_far_plane_samples`,
  `whole_frame_is_far`, `depth_missing`, `far_plane_present`), the observed
  device-depth `min/max` of the first failing frame, and the far-plane polarity
  that was tested. `no_far_plane_samples` is the owner's reported black Chroma
  plate: depth was captured, but no sample reached the far plane the border
  detection chose. Verified by depth-classifier unit tests plus a WARP Green
  Screen take that asserts the three new manifest lines.
- Tagged the playable MP4 preview as BT.709 limited-range SDR with a constrained
  baseline H.264 profile. The encoder previously set none of the colour
  attributes, so players had to guess the transfer function and matrix; the
  attributes are advisory for this convenience artifact and can never cost a
  take its preview. Verified with ffprobe on both the direct encoder evidence
  and the production writer path (`profile=Constrained Baseline`,
  `color_space/primaries/transfer=bt709`, `color_range=tv`). A finished preview
  that cannot be published now removes its own `.partial.mp4` instead of
  leaving a stray file beside the take.
- A failed playable-MP4 open no longer disables the preview for the rest of the
  take. The encoder published itself before any Media Foundation call could
  fail, so a single failed open (for example on a machine with no H.264 MFT)
  silently failed every later open and left the file Media Foundation had
  already created on disk. Every failure path now releases the sink writer, the
  MF apartment and that file, and restores the encoder to an unopened state.
- The depth-SRV cache now keys on the resolved view format as well as the depth
  resource. The format was already computed and stored beside the cache, but a
  resource re-bound through a depth view of another format could still receive
  the stale view and sample depth with the wrong interpretation.
- The AVI writer refuses a capture path the active ANSI code page cannot
  represent instead of silently writing a mis-named file. libgmavi only accepts
  a narrow path while every other artifact in the take uses the wide path, so a
  lossy conversion opened a different file than the one finalization renamed:
  the take failed at rename and left a stray AVI behind. The pass now fails at
  frame 0 with the real reason.
- WAV inspection now bounds the declared `data` chunk size by the bytes actually
  present. A truncated header that still promises samples is reported as having
  no audio instead of setting `WAV present`.

### Replay timing and input

- Added native **Deadlock developer console** passthrough. Pressing the engine
  console key (grave/backquote) while the SMVM menu is closed hands the keyboard
  back to Deadlock and forwards that same key, so the game's own console opens
  and accepts typing without suppression. Pressing the key again re-takes SMVM
  input. The game's console is no longer blocked by the Free Camera input
  takeover, and no custom console is needed.
- Made the fixed `-` and `+` camera-speed shortcuts share one modifier-free
  binding: a held Shift is tolerated so the main-row `+` (Shift+`=`) and `-`
  both fire, and the numpad `+`/`-` are aliases of `OemPlus`/`OemMinus`.
  Ctrl, Alt, and Windows-key chords still require an explicit binding.
- Allowed modifier-free campath placement bindings such as Mouse3 to fire while
  Shift boost or another movement modifier is held. Explicit bindings such as
  Ctrl+Mouse3 still require their configured modifier.
- Added guarded `Left Arrow` / `Right Arrow` stepping across
  `1/4x`, `1/2x`, `1x`, `2x`, and `4x`, including nearest-direction handling
  for custom speeds and no repeat stepping.
- Prevented fixed `N` and `-/+` movie-maker shortcuts from firing while the Tab
  menu owns text/edit input.
- Kept fixed `N` Pause/Resume reachable while Shift boost is held; Ctrl, Alt,
  Windows-key, and explicitly configured modifier chords remain strict.
- Corrected Green Screen output after the `t1601-1793` physical take exposed a
  fully black Chroma AVI. Chroma now captures the retained world depth, applies
  the selected key color again on the bounded writer thread, uses a tiny
  reversed-Z far-plane tolerance for the live draw, and reports key/subject
  coverage. A black or solid-key plate can no longer pass group validation.
- Added a movie-only one-tick preroll seek before both World and Chroma runs.
  Each pass now resumes into Campath 1 from the same exact paused boundary;
  normal non-recording playback keeps its existing near-start tolerance.
- Made an open menu own the pointer messages ImGui never consumes.
  `WM_MOUSEWHEEL` and the button transitions were already gated on `menu_open`,
  but double-click and tilt-wheel (`WM_MOUSEHWHEEL`) were only suppressed under
  the camera input takeover, which is explicitly false while the menu is open.
  They therefore fell through to Deadlock: a double-click inside the menu
  reached the game as a fire action and a tilt gesture reached its weapon/zoom
  bindings. Both are now consumed whenever the menu or the camera takeover owns
  the pointer, via a new `OwnsMenuPointerMessages` policy with a native suite
  case.

### Launcher and tooling

- Added a **CAMPATHS** tab to the in-game movie menu after PASSES. It revives
  the path page (name, Save, Save As, Open, New, Close, keyframe list) and wires
  the Save-As / Open-Path modals into the live frame, so a saved keyframe bunch
  can be given a name instead of always writing "Untitled Path".
- Added a **Save Path** button to the in-game Campath list that saves the whole
  placed keyframe bunch in one action. It uses the existing managed save path,
  which creates a new named file when the session has no saved file yet. An
  unnamed path now opens the Save-As name prompt first.
- Added a fast **Exit Deadlock** command. The launcher exposes
  `EXIT DEADLOCK (FORCE)` next to Play while the game runs, and the in-game
  effects panel (CapsLock > About) queues `exit_deadlock` so the game can be
  force-closed without leaving the game. Both use the same process-name force
  kill and log the terminated count.
- Added an optional first-party **Developer Console** window themed for
  Deadlock MVM. It attaches a read/command view to the already-owned VConsole
  connection (`ReplayController.ConsoleLine` /
  `SendConsoleCommand`) instead of opening a second socket, so replay telemetry
  keeps working and the game's own developer console is left available.
- Made in-game **Exit Deadlock** require confirmation. It was a full-width
  button on the informational About tab that force-closed the game on a single
  click, with the only warning in a hover tooltip. It now renders as a danger
  button and routes through the existing destructive-action modal, which also
  states that an armed or in-progress recording is lost. The modal's popup id is
  a constant rather than its title, so two different confirmations cannot leave
  a stale modal open.
- Added [KNOWN-ISSUES.md](KNOWN-ISSUES.md): a register of the defects found by
  code review, the evidence for each, and the ones left open, including the
  unbounded writer join at take finalization and the comparison against
  `cravvnn/deadlock-dolly` on shared features.

## [1.0.0] - 2026-08-26

### Replay workflow

- Added replay discovery/import, selected-replay launch, and an opening lock that reports **Launching replay...** until the new process is observed.
- Added paused demo startup, automatic Deadlock HUD hiding, automatic Free Camera acquisition, and protected replay-only camera ownership.
- Added a compact replay timeline with scrubbing, typed tick seeking, one-tick stepping, pause/resume, and an always-clear top-left transport indicator.
- Made every seek wait for authoritative landing and finish paused, including immediate fresh-demo seeks such as tick 1550.
- Fixed stale skip-start parsing, duplicate position-query pressure, replay streaming origin drift, post-seek missing geometry, severe frame stalls, and the related crash path.

### Camera and Campaths

- Added paused render-frame Free Camera movement, mouse look with corrected Y direction, FOV wheel and typed FOV input, roll, and adjustable movement speed.
- Added `Mouse3` Campath placement, camera markers, connecting lines, a taller left-side Campath list, selected/all clearing, and undo/redo support.
- Added smooth whole-path cubic Campath evaluation with fractional replay timing and continuous interior motion.
- Added **Play Cinematic** after three Campaths, protected travel to Campath 1, and a fresh-`Space` readiness gate.
- Added optional cinematic **Hide UI** behavior and removed the redundant timeline Add Keyframe control.

### Playback timing

- Added `host_timescale` playback presets at `1/4x`, `1/2x`, `1x`, `2x`, and `4x`, plus custom 1%-1000% input.
- Decoupled playback-speed actions from optional native camera connectivity and preserved them across same-replay reconnects.
- Kept Campath evaluation on Deadlock's fractional render clock so camera and character motion remain smooth at altered speed.

### Recording presentation

- Removed minion/creep health bars through replay-scoped class-specific health-particle predicate hooks.
- Removed tower/objective through-wall outlines through uniquely resolved tower-class outline-policy hooks.
- Prevented angle-dependent close-camera tower transparency by owning the exact live near-opacity value during replay presentation.
- Added bounded one-second installation retries and separate installed/observed/enforced/retrying status for all three native presentation owners.
- Retained targeted reversible HUD, health, status, glow, opacity, and Panorama controls while removing unsafe near-plane, particle-stop, broad layout, and global halo experiments.

### Reliability and recovery

- Added serialized presentation transactions, generation-scoped action leases, bounded startup/reconnect behavior, and fail-closed signature validation.
- Advanced the typed managed/native wire contract to protocol v16 for the V1 presentation status semantics, preventing mixed old/new components from handshaking as compatible.
- Gated native loading to the selected executable path, exact replay arguments, and PID/start-time identity; indeterminate loads are polled without duplicate injection.
- Made host loss before the first managed snapshot retire command-line bootstrap suppression and return local presentation to Deadlock defaults.
- Added a global 180-second first-client deadline so an orphaned early native load restores presentation and unloads when the launcher never connects.
- Retired typed-seek and timeline-scrub leases whenever a protected seek starts, including while the editor is hidden.
- Made tower-opacity ownership preserve exact live baselines, avoid detached storage, and retain recovery state across faulting reads or writes.
- Made `F2` enter/retry only, `Escape` the normal closed-menu Free Camera exit, and `F9` the hard emergency Exit + Restore path.
- Ensured normal exit, launch failure, replay replacement, host loss, reconnect, shutdown, and DLL unload apply the matching inverse state.
- Disabled normal gameplay controls while replay Free Camera owns input, while keeping recovery and cinematic controls reachable.

### Verification

- Expanded managed coverage to 495 tests.
- Added strict native `/W4 /WX` policy, protocol, timing, UI, hook-resolution, and transactional restore tests.
- Added a Windows CI workflow for managed tests, strict native build, the portable native suite through CTest, solution build, publish, and package-contract gates.
- Pinned source builds to the .NET 10 SDK family for `.slnx` support while retaining the app's .NET 8 Desktop Runtime target.
- Added an installed-client compatibility gate for the current Deadlock `client.dll` and exact package hash verification.
- Physically accepted the V1.0 replay workflow, tick seeking, performance, altered-speed motion, minion health-bar removal, tower X-ray removal, and close-camera tower opacity behavior on the owner's system.

[1.0.0]: https://github.com/m4rc3lsowhat/Deadlock-MVM/tree/v1.0.0
