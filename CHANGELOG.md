# Changelog

All notable product changes are documented here. Versions follow semantic versioning.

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
