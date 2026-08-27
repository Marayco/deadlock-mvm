# Security and Safety Model

Deadlock MVM is an unofficial local replay tool. It is not affiliated with or endorsed by Valve.

## Intended use

- Local Deadlock replay playback and cinematic composition only
- Deadlock launched with `-insecure -dev -console -condebug`
- Same-user, same-machine launcher and game process
- Current-client validation before accepting a game update

Do not use it in matchmaking or normal live play. The project does not implement an anti-cheat bypass, kernel driver, manual mapper, network service, or remote control endpoint.

## Process access

The managed launcher identifies the exact observed Deadlock process. Before loading, it requires the selected `game\bin\win64` executable path, exact `-insecure` plus `+playdemo <replay>` arguments without a conflicting `-secure`, and a stable PID/start-time identity. It loads the native DLL using standard Windows process APIs: `OpenProcess`, `VirtualAllocEx`, `WriteProcessMemory`, `CreateRemoteThread`, and the target process's `LoadLibraryW`. An indeterminate remote call retains its thread, process handle, and path buffer and is polled on later attempts; the same process is never injected twice. A legacy external camera backend also exposes bounded process read/write abstractions, but the accepted V1 replay camera path is the in-process typed protocol.

The native module must prove an active replay gate before accepting replay-scoped camera work. Process identity, replay generation, heartbeat, payload validation, and request epochs prevent stale actions from crossing process or replay replacement.

## Native modification policy

- Signatures and RTTI matches must be unique for the current loaded image.
- Failed, partial, or ambiguous validation fails closed.
- Multi-slot hook transactions publish all required targets or roll back all of them.
- Original pointers and live values are captured before ownership.
- Hooks pass through whenever SMVM does not own replay presentation.
- Unload waits for in-flight calls and restores exact originals.
- No accepted path patches shared renderer code, changes the near plane, or destroys particle collections.

## Local communication and data

VConsole and the SMVM named pipe are local-machine control surfaces. Protocol framing is typed, versioned, size-bounded, and epoch-scoped. An early native load has one global 180-second first-client deadline across pipe retries; if the launcher never connects, native cleanup restores owned presentation before unloading. User settings, Campaths, and logs are stored under `%LOCALAPPDATA%\DeadlockMVM`; imported demos are copied into Deadlock's replay folder. The application has no updater, telemetry service, cloud account, or embedded secret requirement.

## Recovery

`F9` is the hard emergency **Exit + Restore** route. It restores Deadlock UI/presentation immediately, invalidates stale camera work, and releases ownership. Closed-menu `Escape` is the normal Free Camera exit. Host loss, replay replacement, managed shutdown, and native unload also apply inverse cleanup. A host disconnect before the first validated snapshot explicitly retires the temporary replay-argument bootstrap suppression and returns the local presentation mode to Deadlock.

If a Deadlock update produces unexpected overlays, opacity, performance, or camera behavior:

1. press `F9`;
2. close Deadlock;
3. preserve `%LOCALAPPDATA%\DeadlockMVM\logs\launcher.log` and the Deadlock `console.log`;
4. rerun the exact-client compatibility gate; and
5. do not resume physical use until signatures/defaults and restoration are re-audited.

## Distribution status

The V1.0 local package is framework-dependent and unsigned. Code signing, installer/uninstaller behavior, SmartScreen reputation, clean-machine verification, and public binary distribution are not proven by source tests. The repository has no root license file; access to source does not by itself grant redistribution permission.
