# Compatibility Record

## V1.0 accepted environment

- Operating system: Windows x64
- Renderer: Direct3D 11
- Managed runtime target: .NET 8 Windows Desktop
- Source-build SDK: .NET SDK 10.0.301 via `global.json` with `latestFeature`
  roll-forward (`.slnx` requires SDK 9.0.200 or newer)
- Native toolchain: Visual Studio 2022, C++20, x64
- Acceptance replay: `75438101-6448.dem`
- Installed client used by the V1.0 exact-client gate: `<Deadlock install>\game\citadel\bin\win64\client.dll`
- Installed client SHA-256: `5C021DC779C8E050F5FDF368A1586C40165D878F2C880DAD712ED09530678123`

The path is machine-specific; the hash identifies the exact client image tested. V1.0 automated validation resolved all three health-particle predicate slots, all five tower outline-policy slots, and the tower other-near-opacity registration in that image. The owner physically accepted replay launch/startup, pause/seek behavior, performance, timescale motion, minion health-bar suppression, tower through-wall outline suppression, and close-camera tower opacity on the corresponding installation.

## After a Deadlock update

Never assume an old RVA, vtable slot address, ConVar registration object, or captured default is still valid. The production resolvers use current-image patterns and RTTI rather than stored absolute addresses, but a changed implementation still requires proof.

1. Record the new `client.dll` SHA-256.
2. Build the exact source tree in Release.
3. Set `DEADLOCK_MVM_TEST_CLIENT_DLL` to the new client and run the native executable directly.
4. Require unique resolution and complete transactional publish/restore.
5. Launch only a local replay with `-insecure`.
6. Verify F9 restoration, tick seeking, pause/resume, raw camera input, Campaths, playback speed, minion bars, tower X-ray, and tower near-opacity.

A portable native PASS or successful source build is not current-client proof if the environment variable was not set. An exact-client pass is not rendered proof until the owner checks the packaged artifact in the real game.

## Replay/client mismatch

Older replay files can reference resources or classes no longer present in the installed client. Missing pickups, shop models, or other replay assets may be compatibility artifacts rather than overlay cost. Do not mask those symptoms with broad global render mutations.
