# Building and Verifying V1.0

Deadlock MVM is a Windows x64 mixed managed/native project. Run all commands from the repository root in PowerShell.

## Prerequisites

- .NET 10 SDK (`global.json` requests `10.0.301` with `latestFeature`
  roll-forward)
- Visual Studio 2022 with **Desktop development with C++**
- Windows 10/11 SDK
- CMake 3.25 or newer
- Current Deadlock installation for the exact-client compatibility gate

`native\build-native.ps1` searches Visual Studio Community, Professional, and Enterprise CMake installations, then falls back to `cmake` on `PATH`.

The solution uses `.slnx`, which requires .NET SDK 9.0.200 or newer; use the
repository-pinned .NET 10 SDK for reproducible V1.0 builds. This does not change
the published application's .NET 8 managed-runtime requirement. See Microsoft's
[`.slnx` compatibility note](https://learn.microsoft.com/en-us/dotnet/core/compatibility/sdk/10.0/dotnet-new-sln-slnx-default).

## Managed tests

```powershell
dotnet test DeadlockMVM.slnx -c Release
```

This builds the test graph and runs the xUnit policy, parsing, state-machine, protocol, replay, camera, Campath, settings, and launcher lifecycle tests.

## Strict native build and portable tests

```powershell
powershell -NoProfile -ExecutionPolicy Bypass `
    -File native\build-native.ps1 `
    -Configuration Release

native\build\DeadlockMVM.Native.Tests\Release\DeadlockMVM.Native.Tests.exe
$ctestCandidates = @(
    'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe',
    'C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe',
    'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
)
$ctest = $ctestCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $ctest) { $ctest = (Get-Command ctest -ErrorAction Stop).Source }
& $ctest --test-dir native\build -C Release --output-on-failure
```

The native targets compile as C++20. The production DLL uses `/W4 /WX /permissive- /EHsc /guard:cf` and linker hardening `/DYNAMICBASE /NXCOMPAT /GUARD:CF`. Native tests cover payload sizes, input/ownership policy, timeline/cinematic policy, Campath math, hook resolution contracts, and transactional cleanup.

## Installed-client compatibility gate

The native test executable runs portable tests without a game install. Its exact `client.dll` checks run only when `DEADLOCK_MVM_TEST_CLIENT_DLL` is set:

```powershell
$env:DEADLOCK_MVM_TEST_CLIENT_DLL = `
    '<Deadlock install>\game\citadel\bin\win64\client.dll'

native\build\DeadlockMVM.Native.Tests\Release\DeadlockMVM.Native.Tests.exe
```

Use the actual path for the machine under test. This gate maps the DLL without initializing it, requires unique resolution of all three creep health-bar slots, all five tower outline slots, and the tower near-opacity registration, transactionally publishes/restores the eight pointer owners plus inactive fade owner, and unloads the mapped image.

Do not claim installed-client compatibility from CTest or the native PASS line alone when the environment variable was absent.

## Continuous integration boundary

`.github/workflows/ci.yml` runs on Windows and covers the managed tests, strict
native build, the portable native suite through CTest, solution and developer-tool
builds, publish, and package-contract checks. The hosted runner intentionally does not contain
Deadlock and does not set `DEADLOCK_MVM_TEST_CLIENT_DLL`. CI therefore cannot
run the installed-client signature/transaction gate or any physical replay,
raw-input, rendered-visual, camera-feel, or performance acceptance.

## Build and publish

```powershell
dotnet build DeadlockMVM.slnx -c Release

dotnet build LiveVerify\LiveVerify.csproj -c Release
dotnet build tools\MvmProbe\MvmProbe.csproj -c Release

dotnet publish `
    src\DeadlockMVM.Launcher\DeadlockMVM.Launcher.csproj `
    -c Release `
    -r win-x64 `
    --self-contained false `
    -o release
```

The launcher project invokes the native Release build and copies `DeadlockMVM.Native.dll` beside the managed output. `LiveVerify` and `MvmProbe` are developer verification tools outside the shipping solution and are built separately. The framework-dependent publish folder must contain the EXE, both managed assemblies, the native DLL, `.deps.json`, `.runtimeconfig.json`, `THIRD_PARTY_NOTICES.md`, and `THIRD_PARTY_LICENSES\DearImGui-LICENSE.txt`. PDBs may be retained for internal diagnostics; V1 maps repository paths to `/_/` before emitting them.

## Exact artifact verification

```powershell
Get-FileHash release\DeadlockMVM.Launcher.exe -Algorithm SHA256
Get-FileHash release\DeadlockMVM.Launcher.dll -Algorithm SHA256
Get-FileHash release\DeadlockMVM.Core.dll -Algorithm SHA256
Get-FileHash release\DeadlockMVM.Native.dll -Algorithm SHA256

Get-FileHash native\build\artifacts\Release\DeadlockMVM.Native.dll -Algorithm SHA256
```

The built and published native hashes must match. Compare managed build/publish files by size and SHA-256 when recording an acceptance artifact.

## Release evidence boundaries

- Unit/native gates prove source behavior and strict compilation.
- Hosted CI proves only its portable Windows build/test/package contract.
- Installed-client validation proves current signatures and reversible transactions against one exact `client.dll` image.
- Package hashes prove which local files were tested.
- Only a physical owner run proves real raw input, rendered visuals, camera feel, and performance.
- Local gates do not prove signing, SmartScreen reputation, installer behavior, clean-machine behavior, a GitHub push, or a public release.

Generated `release`, `native/build`, `bin`, `obj`, `TestResults`, live probe output, demos, logs, and IDA databases are ignored and must not be committed.
