#include "look_pipeline.hpp"
#include "look_capture_policy.hpp"
#include "device_failure_policy.hpp"
#include "engine_movie_audio.hpp"
#include "look_settings.hpp"
#include "world_depth_capture.hpp"
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deadlock_mvm;
using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT kWidth = 64, kHeight = 32;
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void Check(HRESULT result, const char* message) { Require(SUCCEEDED(result), message); }
struct Rig {
    HWND window{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapchain;
    ComPtr<ID3D11Texture2D> buffer, depth;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth_view;
    LookPipeline pipeline;
    Rig() {
        // Hidden window: WARP exercises the real D3D11 resource and export paths
        // without launching Deadlock or taking focus/cursor ownership.
        window = CreateWindowExW(0, L"STATIC", L"MVM capture verification", WS_POPUP,
            0, 0, kWidth, kHeight, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(window != nullptr, "hidden test window creation");
        DXGI_SWAP_CHAIN_DESC description{};
        description.BufferDesc.Width = kWidth;
        description.BufferDesc.Height = kHeight;
        description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        description.BufferCount = 1;
        description.OutputWindow = window;
        description.Windowed = TRUE;
        description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        Check(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
            0, nullptr, 0, D3D11_SDK_VERSION, &description, &swapchain, &device,
            nullptr, &context), "WARP swapchain creation");
        Check(swapchain->GetBuffer(0, IID_PPV_ARGS(&buffer)), "backbuffer acquisition");
        Check(device->CreateRenderTargetView(buffer.Get(), nullptr, &target), "RTV creation");
        D3D11_TEXTURE2D_DESC dd{};
        dd.Width = kWidth; dd.Height = kHeight; dd.MipLevels = 1; dd.ArraySize = 1;
        dd.Format = DXGI_FORMAT_D32_FLOAT; dd.SampleDesc.Count = 1;
        dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        Check(device->CreateTexture2D(&dd, nullptr, &depth), "depth texture creation");
        Check(device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view), "DSV creation");
        Require(pipeline.Initialize(device.Get()), "pipeline initialization");
        ConfigureWorldDepthObservation(true, kWidth, kHeight);
        ObserveWorldDepthView(depth_view.Get());
    }
    ~Rig() {
        ShutdownWorldDepthCapture();
        ConfigureWorldDepthObservation(false, 0, 0);
        pipeline.Reset();
        context->ClearState();
        if (window) DestroyWindow(window);
    }
    void Scene(float value) {
        const float color[]{value, value, value, 1};
        context->ClearRenderTargetView(target.Get(), color);
        context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, .375f, 0);
        ID3D11RenderTargetView* rtv = target.Get();
        context->OMSetRenderTargets(1, &rtv, depth_view.Get());
    }
    void Frame(const LookSettings& settings, std::uint64_t noise_key,
        std::uint64_t camera_sequence) {
        const auto status = pipeline.Process(context.Get(), buffer.Get(), settings, noise_key);
        Require(status == LookProcessStatus::Applied || status == LookProcessStatus::Bypassed,
            "pipeline processing must succeed");
        const CameraSample camera{0, 0, 0, 0, 0, 0, 90};
        CaptureMovieFrame(device.Get(), context.Get(), swapchain.Get(), 100, &camera,
            camera_sequence, status == LookProcessStatus::Applied ? pipeline.SourceTexture() : nullptr);
    }
};
std::vector<unsigned char> Bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    Require(static_cast<bool>(input), "capture output exists");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
std::vector<std::uint8_t> MakeWave(const std::uint32_t data_bytes) {
    std::vector<std::uint8_t> bytes(44u + data_bytes, 0);
    std::memcpy(bytes.data(), "RIFF", 4);
    std::memcpy(bytes.data() + 8, "WAVE", 4);
    std::memcpy(bytes.data() + 12, "fmt ", 4);
    bytes[16] = 16;
    bytes[20] = 1;
    bytes[22] = 2;
    std::memcpy(bytes.data() + 36, "data", 4);
    bytes[40] = static_cast<std::uint8_t>(data_bytes & 0xFFu);
    bytes[41] = static_cast<std::uint8_t>((data_bytes >> 8u) & 0xFFu);
    bytes[42] = static_cast<std::uint8_t>((data_bytes >> 16u) & 0xFFu);
    bytes[43] = static_cast<std::uint8_t>((data_bytes >> 24u) & 0xFFu);
    return bytes;
}
void CheckRawDepth(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::string line;
    std::getline(input, line); Require(line == "Pf", "raw depth PFM signature");
    std::getline(input, line); Require(line == "64 32", "raw depth dimensions");
    std::getline(input, line); Require(line == "-1.0", "raw depth little-endian float");
    std::array<float, kWidth * kHeight> pixels{};
    input.read(reinterpret_cast<char*>(pixels.data()), sizeof(pixels));
    Require(static_cast<bool>(input), "raw depth full payload");
    for (const auto value : pixels) Require(value == .375f, "creative look must leave raw device depth exact");
}
void Begin(const std::filesystem::path& path, const std::string& name, const LookSettings& settings) {
    const auto directory = path.string();
    MovieCaptureConfiguration config{};
    config.active = true; config.capture_name = name; config.take_directory = directory;
    config.output_width = kWidth; config.output_height = kHeight;
    config.pass_flags = movie_capture_pass_beauty | movie_capture_pass_world_depth_pfm;
    config.capture_audio = false;
    config.look = settings;
    SyncMovieCapture(config);
    Require(GetWorldDepthCaptureStatus().active, "production capture session starts");
    Require(HasActiveMovieCaptureIdentity(name, directory), "active take matches its full identity");
    Require(!HasActiveMovieCaptureIdentity("replacement", directory),
        "unrelated take name cannot bypass upload readiness");
    Require(!HasActiveMovieCaptureIdentity(name, (path.parent_path() / "other" / name).string()),
        "same name in a different directory cannot inherit active writer readiness");
}
void End(std::uint64_t expected_frames) {
    SyncMovieCapture({});
    const auto state = GetWorldDepthCaptureStatus();
    Require(!state.failed && !state.incomplete, "production capture completes without partial files");
    Require(state.observed_frames == expected_frames, "authoritative captured frame count");
    Require(state.beauty_tga_frames_written == expected_frames, "Beauty TGA write count");
    Require(state.depth_pfm_frames_written == expected_frames, "raw PFM write count");
}
}
int main() {
    try {
        const auto root = std::filesystem::temp_directory_path() /
            (L"DeadlockMVM-CaptureLook-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        std::filesystem::create_directories(root);
        Rig rig;
        {
            // The engine depth is typed (D32_FLOAT) here, so the direct SRV
            // fails and this exercises the typeless-copy fallback used by the
            // live depth-of-field effect.
            ComPtr<ID3D11ShaderResourceView> depthSrv;
            depthSrv.Attach(AcquireObservedWorldDepthShaderResourceView(
                rig.device.Get(), rig.context.Get(), kWidth, kHeight));
            Require(depthSrv != nullptr, "observed world depth yields a sampleable shader view");
        }
        LookSettings neutral{};
        Begin(root / "neutral", "neutral", neutral);
        rig.Scene(.25f); rig.Frame(neutral, 1, 1); End(1);
        Require(!HasActiveMovieCaptureIdentity("neutral", (root / "neutral").string()),
            "finalized take identity cannot bypass replacement readiness");
        const auto original = Bytes(root / "neutral/color/neutral_00000000.tga");
        Require(original.size() == 18 + kWidth * kHeight * 3, "TGA exact dimensions and payload");

        LookSettings exposed{}; exposed.enabled = 1; exposed.exposure = 1; exposed.revision = 2;
        Require(ShouldApplyBeautyLook(exposed, true, false, false), "Beauty replay permits creative effects");
        Require(!ShouldApplyBeautyLook(exposed, true, true, false), "chroma preview bypasses before take acknowledgment");
        Require(!ShouldApplyBeautyLook(exposed, true, false, true), "chroma take bypasses before preview acknowledgment");
        Require(!ShouldApplyBeautyLook(exposed, false, false, false), "non-replay game images bypass");
        LookTakeState take;
        Require(take.Observe(exposed, 100, true).exposure == 1, "arm snapshots exposure");
        LookSettings edited = exposed; edited.exposure = -1; edited.revision = 4;
        Require(take.Observe(edited, 100, true).exposure == 1, "interpass edits cannot change take look");
        Require(take.Observe(edited, 101, true).exposure == -1, "replacement replay generation retires old look");
        Require(take.Observe(exposed, 101, false).exposure == 1, "completed take returns live controls");
        Begin(root / "exposure", "exposure", exposed);
        rig.Scene(.25f); rig.Frame(exposed, 2, 2); End(1);
        const auto graded = Bytes(root / "exposure/color/exposure_00000000.tga");
        const auto manifest_bytes = Bytes(root / "exposure/deadlockmvm_capture.txt");
        std::string manifest(manifest_bytes.begin(), manifest_bytes.end());
        std::erase(manifest, '\r');
        Require(manifest.find("Reshade schema/revision: 1/2\n") != std::string::npos,
            "capture manifest records exact frozen look revision");
        Require(manifest.find("Reshade enabled/strength: 1/1\n") != std::string::npos,
            "capture manifest records enabled strength");
        Require(manifest.find("Reshade exposure/contrast/saturation/vibrance: 1/1/1/0\n") != std::string::npos,
            "capture manifest records the applied exposure values");
        Require(manifest.find("Reshade LUT RGB float32 LE FNV1a64: 0\n") != std::string::npos,
            "capture without LUT records no LUT content hash");
        Require(manifest.find("pre-effect cadence; raw depth/chroma bypass") != std::string::npos,
            "capture manifest declares cadence and compositing scope");
        Require(graded.size() == original.size(), "Beauty preserves dimensions");
        for (std::size_t i = 18; i < graded.size(); ++i)
            Require(graded[i] > original[i] + 10 && graded[i] < 150, "exposure genuinely baked into Beauty pixels");
        CheckRawDepth(root / "neutral/depth/zdepth_00000000.pfm");
        CheckRawDepth(root / "exposure/depth/zdepth_00000000.pfm");
        Require(Bytes(root / "neutral/depth/zdepth_00000000.pfm") ==
            Bytes(root / "exposure/depth/zdepth_00000000.pfm"), "raw depth bytes identical across grades");
        Require(WaveDataChunkBytes(nullptr, 0) == 0, "null WAV buffer is rejected");
        const auto empty_wave = MakeWave(0);
        Require(WaveDataChunkBytes(empty_wave.data(), empty_wave.size()) == 0,
            "44-byte WAV header has no audio samples");
        const auto filled_wave = MakeWave(512);
        Require(WaveDataChunkBytes(filled_wave.data(), filled_wave.size()) == 512,
            "WAV data chunk size is detected");

        LookSettings grain{}; grain.enabled = 1; grain.grain_strength = .2f; grain.revision = 3;
        Begin(root / "grain", "grain", grain);
        rig.Scene(.25f); rig.Frame(grain, 10, 5);
        rig.Scene(.25f); rig.Frame(grain, 11, 5);
        Require(GetWorldDepthCaptureStatus().observed_frames == 2,
            "identical Presents are preserved to keep the capture timebase");
        rig.Scene(.35f); rig.Frame(grain, 12, 5);
        End(3);
        CheckRawDepth(root / "grain/depth/zdepth_00000002.pfm");
        Require(IsTerminalD3D11PresentFailure(DXGI_ERROR_DEVICE_REMOVED) &&
            IsTerminalD3D11PresentFailure(DXGI_ERROR_DEVICE_RESET), "terminal GPU failures retire ownership");
        Require(!IsTerminalD3D11PresentFailure(S_OK) &&
            !IsTerminalD3D11PresentFailure(DXGI_STATUS_OCCLUDED) &&
            !IsTerminalD3D11PresentFailure(DXGI_ERROR_INVALID_CALL),
            "occlusion and resize contention do not destroy valid GPU ownership");
        Begin(root / "fault", "fault", neutral);
        rig.Scene(.25f); rig.Frame(neutral, 1, 1);
        // Inject the cleanup boundary, not actual driver removal. Exercise the
        // production writer/audio finalizer and its persistent failure report.
        AbortMovieCaptureForDeviceFailure();
        const auto failure = GetWorldDepthCaptureStatus();
        Require(!failure.active && failure.failed && failure.incomplete,
            "device failure finalizes writer and preserves failed/partial status");
        Require(!HasActiveMovieCaptureIdentity("fault", (root / "fault").string()),
            "failed capture loses continuation identity");
        const auto failed_manifest = Bytes(root / "fault/deadlockmvm_capture.txt");
        const std::string failed_text(failed_manifest.begin(), failed_manifest.end());
        Require(failed_text.find("Failure observed: yes") != std::string::npos,
            "injected device failure is persisted to the capture manifest");
        std::cout << "PASS: WARP production capture Beauty exposure, exact raw PFM, grain cadence and changed-scene capture\n"
                  << "Synthetic artifacts: " << root.string() << '\n';
        return 0;
    } catch (const std::exception& error) {
        ShutdownWorldDepthCapture();
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
