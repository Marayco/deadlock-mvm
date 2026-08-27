# V1.0 Architecture

## Runtime topology

Deadlock MVM has four cooperating runtime boundaries:

1. The WPF launcher detects Steam/Deadlock, manages replay files, starts the selected replay, monitors processes, and owns user settings/logs.
2. The managed SMVM coordinator observes the active process/replay generation, serializes replay and presentation transactions, drives VConsole, and publishes typed snapshots to the native module.
3. The native x64 DLL is loaded into the observed Deadlock process through the ordinary Windows `LoadLibraryW` remote-thread path. It verifies replay state, hooks the replay camera, consumes raw input, renders Dear ImGui through D3D11, and evaluates Campaths on render frames.
4. Deadlock's localhost VConsole channel supplies replay commands/state and reversible console presentation controls.

The launcher remains the long-lived owner even when its WPF window hides. A single-instance mutex prevents two coordinators from competing for VConsole and presentation ownership.

## Protocol

The current managed/native protocol is v16. Its request header is fixed-size and validated for magic, version, message type, request ID, payload size, and expected response shape. The current SMVM snapshot schema is v9 and 744 bytes; matching static/layout tests exist on both sides.

Named-pipe messages are bounded and typed. Responses retain FIFO order and the connection epoch that produced them. Malformed framing retires the pipe. Process identity, replay generation, heartbeat freshness, and the native replay gate constrain camera-scoped actions. The initial client accept has one 180-second deadline across every pipe retry; expiry takes the normal restoration and unload path. Indeterminate `LoadLibraryW` completion remains a single PID/start-time-owned operation that later attempts only poll.

## Replay state and seeking

The managed replay controller parses Deadlock console output into explicit unknown/paused/playing/transition state. It distinguishes a skip-start destination from an actually landed tick. One outstanding position query prevents duplicate buffered replies from impersonating multiple polling intervals.

A seek is a protected transaction: retire older typed/scrub leases even when the editor is hidden, freeze conflicting UI actions, preserve the rendered shot, resume if required, submit one destination, wait for skip completion or authoritative tick proximity, pause, synchronize the hidden roaming/visibility origin, and reacquire the camera. Completion is never published solely because Deadlock echoed that a skip started.

## Camera and input

The native camera hook owns only a confirmed replay roaming camera. Manual camera motion uses render delta time, so paused composition remains responsive. Raw `WM_INPUT` drives mouse look; the guarded legacy fallback exists only for systems where raw input is not delivered and has a 75 ms settle window after reacquisition.

Input ownership is state-based: the menu owns interaction input while open, Free Camera owns normal gameplay movement while active, Campath playback owns the camera while rolling, and Escape/F9/Alt+F4 recovery routes remain reachable. Generation/epoch changes invalidate stale queued actions.

## Campaths

Campath documents persist outside the repository under `%LOCALAPPDATA%`. Keys contain an integer replay tick and Position/Pitch/Yaw/Roll/FOV. The native evaluator samples a bounded fractional render clock. Position and FOV use a whole-path cubic curve with endpoint-only acceleration/deceleration; angles use wrap-aware continuous interpolation.

Editor state and playback state are distinct. Placement guides are world-rendered editor aids. Cinematic playback first travels through the protected seek path to key 1, arms a fresh-Space gate, then transfers camera ownership to the evaluator.

## Recording presentation

The managed recording profile owns 20 current-build console controls for Panorama, health/status/name rendering, glow, and camera clipping opacity. Ordinary pause/menu/seek transitions reassert only the minimal runtime subset; full profile work is reserved for a new process/replay/reconnect or owner-mode transition.

Three native components cover paths not reliably controlled by ConVars:

- `npc_healthbar_hook`: atomically replaces the exact health-particle predicate slots for lane and neutral creep classes.
- `tower_outline_hook`: atomically replaces five exact tower/boss outline-policy slots.
- `tower_fade_override`: captures and enforces the exact live tower other-near-opacity value without patching the shared alpha setter; it never writes detached storage and keeps its exact restore record when a guarded read/write faults.

Each resolver requires unique signatures and expected RTTI/current-image structure. Partial or ambiguous resolution fails without mutation. Installed components stop scanning; missing ones retry independently at one-second intervals. Hot paths do not allocate or scan. Pointer hooks drain in-flight calls before restoration/unload.

## Restoration and failure behavior

Forward presentation work and inverse restoration are serialized. The hard F9/host-loss generation debt cannot be canceled by a stale managed snapshot. Command-line bootstrap suppression is only a bridge to the first validated snapshot; any host disconnect retires it before the connection's edge-trigger guard, and a pre-snapshot disconnect returns local presentation to Deadlock mode. Normal exit, replay replacement, host loss, connection retirement, final shutdown, and DLL unload all invalidate forward ownership and apply the corresponding inverse.

No accepted V1 path changes the global near plane, stops live game particle collections, alters global halo brightness, or zeroes old/new layout dimensions. Those experiments were rejected because they were unsafe, non-reversible, or correlated with severe render starvation.

## Source map

| Area | Primary paths |
| --- | --- |
| Launcher and lifecycle | `src/DeadlockMVM.Launcher` |
| Replay, settings, commands, protocol client | `src/DeadlockMVM.Core` |
| Native camera, overlay, input, visual owners | `native/DeadlockMVM.Native` |
| Managed test suite | `tests/DeadlockMVM.Core.Tests` |
| Native policy and installed-client tests | `native/DeadlockMVM.Native.Tests` |
| Current/historical research | `tools/research` |
