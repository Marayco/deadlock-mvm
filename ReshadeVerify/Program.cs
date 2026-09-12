using System.Buffers.Binary;
using DeadlockMVM.Core.Models;
using DeadlockMVM.Core.Services;
using DeadlockMVM.Core.Native.InProcess;
int checks = 0;
void Check(bool test, string description) { if (!test) throw new Exception(description); checks++; }
void Reject(Action action, string description) { try { action(); } catch (Exception ex) when (ex is InvalidDataException or ArgumentOutOfRangeException or System.Text.Json.JsonException) { checks++; return; } throw new Exception(description); }
var neutral = new LookSettings();
Check(neutral.IsValid && !neutral.Enabled && neutral.Contrast == 1 && neutral.GammaR == 1, "Neutral defaults");
Check(!(neutral with { Exposure = float.NaN }).IsValid, "Reject NaN");
Check(!(neutral with { BloomQuality = 3 }).IsValid, "Reject unknown quality");
Check(!(neutral with { GammaR = 0 }).IsValid, "Reject zero gamma");
Reject(() => neutral.SetValue(0, 2), "Reject out-of-range strength");
for (int i = 0; i < 6; i++) Check(LookPresetService.Factory(i).IsValid, "Factory preset valid");
var cube = "TITLE \"Identity\"\nLUT_3D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n# red fastest\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
var loaded = LookPresetService.ParseCube(cube, neutral) with { LutRevision = 4 };
Check(loaded.IsValid && loaded.LutSize == 2 && loaded.LutRgb!.Length == 24, "Identity LUT parsed");
Check(loaded.LutHash.Length == 64 && loaded.LutHash == LookPresetService.ParseCube(cube, neutral).LutHash, "Stable content hash");
Reject(() => LookPresetService.ParseCube(cube.Replace("LUT_3D_SIZE 2", "LUT_3D_SIZE 34"), neutral), "Reject oversized LUT");
Reject(() => LookPresetService.ParseCube(cube.Replace("DOMAIN_MAX 1 1 1", "DOMAIN_MAX 2 2 2"), neutral), "Reject unsupported domain");
Reject(() => LookPresetService.ParseCube(cube.Replace("1 0 0", "NaN 0 0"), neutral), "Reject nonfinite LUT");
Reject(() => LookPresetService.ParseCube(cube + "1 1 1", neutral), "Reject excess entries");
Reject(() => LookPresetService.ParseCube("LUT_1D_SIZE 2", neutral), "Reject 1D LUT");
var data = InProcessProtocol.SerializeLookLut(loaded);
Check(data.Length == 112 && BinaryPrimitives.ReadUInt64LittleEndian(data) == 4 && BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(8)) == 2, "LUT wire header");
var packed = new byte[140]; (loaded with { Exposure = 1.25f, Revision = 42 }).Write(packed);
Check(BinaryPrimitives.ReadUInt64LittleEndian(packed.AsSpan(8)) == 42 && BinaryPrimitives.ReadSingleLittleEndian(packed.AsSpan(20)) == 1.25f && BinaryPrimitives.ReadUInt64LittleEndian(packed.AsSpan(132)) == 4, "Native wire offsets");
Check(InProcessProtocol.SmvmSnapshotSize == 1368 && InProcessProtocol.Version == 26, "Protocol contract");
foreach (var key in new[] { "CapsLock", "Space", "Left", "Right", "Escape", "OemMinus", "OemPlus", "Ctrl+F12" }) {
    Check(InputBinding.TryParse(key, out var binding), "Parse " + key);
    Check(SmvmInputCode.TryDecode(SmvmInputCode.Encode(binding), out var decoded) && decoded == binding, "Round trip " + key);
    Check(SmvmInputCode.IsBindingAllowedForSlot(129, binding), "Effects accepts " + key);
}
Check(!SmvmInputCode.IsBindingAllowedForSlot(129, new InputBinding(InputBindingKind.Mouse, 3, InputModifiers.None)), "Effects rejects unsupported mouse binding");
var bindingsPath = Path.Combine(Path.GetTempPath(), "mvm-bindings-" + Guid.NewGuid() + ".json");
try {
    var settings = new AppSettings(bindingsPath);
    Check(settings.SmvmEffectsHotkey == "CapsLock", "Effects default");
    settings.SmvmEffectsHotkey = "Ctrl+F12";
    settings.SmvmCinematicStartHotkey = "F6";
    settings.SmvmPlaybackSlowerHotkey = "F7";
    settings.SmvmCancelHotkey = "F11";
    settings.Save();
    var restored = new AppSettings(bindingsPath); restored.Load();
    Check(restored.SmvmEffectsHotkey == "Ctrl+F12" && restored.SmvmCinematicStartHotkey == "F6" && restored.SmvmPlaybackSlowerHotkey == "F7" && restored.SmvmCancelHotkey == "F11", "Changed bindings survive reload");
} finally { if (File.Exists(bindingsPath)) File.Delete(bindingsPath); }
var path = Path.Combine(Path.GetTempPath(), "deadlock-look-" + Guid.NewGuid() + ".json");
try {
    LookPresetService.Save(path, loaded);
    var restored = LookPresetService.Read(path);
    Check(restored.IsValid && restored.LutHash == loaded.LutHash && restored.LutRgb!.SequenceEqual(loaded.LutRgb!) && !restored.Modified, "Portable preset roundtrip");
    File.WriteAllText(path, "{bad"); Reject(() => LookPresetService.Read(path), "Corrupt preset");
    File.WriteAllText(path, "{\"SchemaVersion\":99}"); Reject(() => LookPresetService.Read(path), "Unsupported schema");
} finally { if (File.Exists(path)) File.Delete(path); }
Console.WriteLine($"ReshadeVerify PASS: {checks} checks (model, protocol, LUT, presets; no game/render claims).");
