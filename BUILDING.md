# Building

Windows x64. Install the .NET SDK specified in `global.json` and Visual Studio 2022 with **Desktop development with C++**, a Windows SDK, and CMake.

Run from the repository root:

```powershell
dotnet build DeadlockMVM.slnx -c Release
powershell -NoProfile -ExecutionPolicy Bypass -File native/build-native.ps1 -Configuration Release
native/build/DeadlockMVM.Native.Tests/Release/DeadlockMVM.Native.Tests.exe
ctest --test-dir native/build -C Release --output-on-failure
dotnet run --project ReshadeVerify/ReshadeVerify.csproj -c Release
dotnet run --project KeyboardVerify/KeyboardVerify.csproj -c Release
```

The managed solution contains the product projects; `dotnet test DeadlockMVM.slnx` does not execute regression tests. Run the Reshade verification command above explicitly. Any local legacy test project is separate from the tracked checkout and CI.

CTest includes WARP shader, production capture and actual ImGui panel rendering checks. Menu fixture images are written under native/build/DeadlockMVM.Native.Tests/menu-ui-evidence; these prove layout in a fixture, not game input or replay integration. They use synthetic images and a hidden test window, verify Beauty TGA/raw PFM output and frame cadence, and leave capture evidence in the printed temporary directory. They do not verify a real Deadlock replay. If `ctest` is not on PATH, use the executable bundled with Visual Studio's CMake installation.

Device-removal handling is tested by injecting the capture-abort boundary, without resetting the actual graphics driver. Removal/reset returned by Present latches failure; maintenance finalizes the take as failed, stops its audio, restores input/UI, and performs one bounded resource teardown. Rendering can resume only if a healthy different device reaches the existing hook after cleanup succeeds. Automatic discovery of a replacement swapchain and recovery after a real driver reset remain unverified; restart Deadlock if no replacement arrives. A failed take never silently resumes while the old recording request remains active.

Publish the launcher, native DLL, and bundled .NET runtime:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File package-release.ps1
```

The script creates a fresh `release/portable-<timestamp>/DeadlockMVM-Windows-x64.zip` and SHA256SUMS.txt, preserving previous builds. Extract the ZIP and run `DeadlockMVM/DeadlockMVM.Launcher.exe`. Keep its native DLL and licenses alongside it. The compressed launcher bundles .NET; the native DLL statically links the C++ runtime. Debug symbols, Windows Forms assemblies and non-English framework satellite resources are excluded. WPF trimming stays disabled. Compression trades some startup work for a smaller download.

To check an installed Deadlock build, set `DEADLOCK_MVM_TEST_CLIENT_DLL` and `DEADLOCK_MVM_TEST_ENGINE_DLL` to its `client.dll` and `engine2.dll` before running the native tests. In-game behavior still needs a replay test.
