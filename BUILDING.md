# Building

Windows x64. Install the .NET SDK specified in `global.json` and Visual Studio 2022 with **Desktop development with C++**, a Windows SDK, and CMake.

Run from the repository root:

```powershell
dotnet build DeadlockMVM.slnx -c Release
powershell -NoProfile -ExecutionPolicy Bypass -File native/build-native.ps1 -Configuration Release
native/build/DeadlockMVM.Native.Tests/Release/DeadlockMVM.Native.Tests.exe
```

Publish the launcher, native DLL, and bundled .NET runtime:

```powershell
dotnet publish src/DeadlockMVM.Launcher/DeadlockMVM.Launcher.csproj -c Release -r win-x64 --self-contained true -o release
```

Run `release/DeadlockMVM.Launcher.exe`. Keep the complete folder together.

To check an installed Deadlock build, set `DEADLOCK_MVM_TEST_CLIENT_DLL` and `DEADLOCK_MVM_TEST_ENGINE_DLL` to its `client.dll` and `engine2.dll` before running the native tests. In-game behavior still needs a replay test.
