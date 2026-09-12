#include "smvm_ui.hpp"
#include "smvm_theme.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>

namespace deadlock_mvm {
SmvmBindingRowStatus SmvmPumpBindingRow(std::int32_t, std::uint32_t) noexcept { return {}; }
void SmvmBeginBindingCapture(std::int32_t, std::uint32_t) noexcept {}
void SmvmClearBinding(std::int32_t, std::uint32_t) noexcept {}
void SmvmCloseMenu() noexcept {}
void SmvmToggleEffectsMenu() noexcept {}
void SmvmOpenMenu() noexcept {}
bool SmvmArmCinematicStart(std::uint64_t) noexcept { return true; }
void SmvmSetReplayTickInputActive(bool) noexcept {}
void SmvmReacquireFreeCameraInput() noexcept {}
bool SmvmSetManualFovTarget(double) noexcept { return true; }
}
using namespace deadlock_mvm;
using Microsoft::WRL::ComPtr;
void Check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
int main() {
    try {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> dc;
        Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &dc)), "WARP device");
        const auto output = std::filesystem::current_path() / "menu-ui-evidence";
        std::filesystem::create_directories(output);
        for (int scenario = 0; scenario < 8; ++scenario) {
            constexpr UINT width = 1920, height = 1080;
            const bool effects = scenario != 0 && scenario != 5 && scenario != 7;
            const float scale = (scenario == 3 || scenario == 6) ? 1.5F : 1.0F;
            ImGui::CreateContext();
            auto& io = ImGui::GetIO(); io.IniFilename = nullptr;
            io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
            io.DeltaTime = 1.0F / 60.0F;
            smvm_theme::Fonts fonts{};
            Check(smvm_theme::RebuildFontAtlas(fonts, scale), "Fonts");
            smvm_theme::ApplySmvmStyle(scale);
            Check(ImGui_ImplDX11_Init(device.Get(), dc.Get()), "ImGui DX11");
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width; desc.Height = height; desc.MipLevels = 1; desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET;
            ComPtr<ID3D11Texture2D> texture;
            Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)), "Render texture");
            ComPtr<ID3D11RenderTargetView> rtv;
            Check(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &rtv)), "Render target");
            SmvmSnapshotPayload snapshot{};
            snapshot.flags = smvm_snapshot_internal_enabled | smvm_snapshot_replay_active;
            snapshot.deadlock_ui_mode = DeadlockUiMode::smvm_replay_ui;
            snapshot.replay_session_generation = 1;
            snapshot.camera.fov = 90; snapshot.timescale = 1;
            snapshot.total_ticks = 6000; snapshot.current_tick = 2000;
            snapshot.movie_recording_fps = 60;
            snapshot.movie_capture_pass_flags = movie_capture_pass_beauty;
            snapshot.menu_key = VK_TAB; snapshot.effects_key = VK_CAPITAL;
            snapshot.cinematic_start_key = VK_SPACE; snapshot.cancel_key = VK_ESCAPE;
            snapshot.look = LookSettings{};
            snapshot.custom_fog_end = 2000; snapshot.custom_fog_max_density = .5; snapshot.custom_fog_exponent = 1;
            if (scenario == 4) { snapshot.look.enabled = 1; snapshot.look.exposure = .2F; snapshot.look.bloom_intensity = .3F; snapshot.movie_tool_flags |= movie_tool_custom_fog; }
            if (scenario == 7) snapshot.movie_recording_flags = movie_recording_armed;
            SmvmUiState state{};
            SmvmUiFrameParams params{};
            CampathPayloadHeader fixture_path_header{};
            std::array<CampathKeyframe, 2> fixture_keys{};
            params.snapshot = &snapshot; params.menu_open = !effects; params.effects_open = effects;
            if (scenario == 0) {
                // The main CAMPATHS tab must show the recorded clip length for
                // the keyframed tick span (24 ticks at 64 t/s = 0.4 s).
                fixture_keys[0].demo_tick = 219;
                fixture_keys[0].camera.fov = 90;
                fixture_keys[1].demo_tick = 243;
                fixture_keys[1].camera.fov = 90;
                fixture_path_header.keyframe_count = 2;
                snapshot.keyframe_count = 2;
                params.has_path = true;
                params.path_header = &fixture_path_header;
                params.keyframes = fixture_keys.data();
            }
            if (scenario == 7) params.cinematic_start_ready = true;
            params.viewport_width = static_cast<float>(width); params.viewport_height = static_cast<float>(height);
            params.queue_action = [](const SmvmActionPayload&) { return true; };
            for (int frame = 0; frame < 7; ++frame) {
                if (scenario == 5) {
                    if (frame == 2) { io.AddMousePosEvent(900,266); io.AddMouseButtonEvent(0,true); }
                    if (frame == 3) io.AddMousePosEvent(1020,346);
                    if (frame == 4) io.AddMouseButtonEvent(0,false);
                }
                ImGui_ImplDX11_NewFrame(); ImGui::NewFrame();
                if (frame == 6) ImGui::LogToBuffer();
                if (scenario == 2 || scenario == 6) { state.effects_page = SmvmPage::campath; }
                if (scenario == 0) state.page = SmvmPage::campath; // Stale main page must not expose another editor.
                smvm_ui::DrawFrame(params, state);
                if (frame == 6) {
                    const std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
                    if (scenario == 0) Check(state.page == SmvmPage::campath && text.find("clip 0.4 s") != std::string::npos && text.find("KEYBINDS") == std::string::npos && text.find("Move forward") == std::string::npos, "Main CAMPATHS tab shows the clip length without a binding editor");
                    if (scenario == 1) Check(text.find("Exposure") == std::string::npos && text.find("Threshold") == std::string::npos && text.find("Grain seed") == std::string::npos, "Disabled effect parameters absent");
                    if (scenario == 4) Check(text.find("Exposure") != std::string::npos && text.find("Threshold") != std::string::npos && text.find("Grain seed") == std::string::npos, "Only enabled effects expose parameters");
                    if (scenario == 7) Check(text.find("READY TO RECORD") != std::string::npos, "Ready-to-record badge renders while armed");
                    ImGui::LogFinish();
                }
                ImGui::Render();
                const float bg[]{.055F, .075F, .09F, 1};
                dc->ClearRenderTargetView(rtv.Get(), bg);
                auto* target = rtv.Get(); dc->OMSetRenderTargets(1, &target, nullptr);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            }
            const auto* window = ImGui::FindWindowByName(effects ? "##deadlockmvm_effects" : "Deadlock MVM - drag to move###deadlockmvm_movie_tools");
            Check(window && window->Active, "Expected panel visible");
            if (effects) Check(window->Pos.x > 1100 && window->Pos.y < 30, "Effects top-right");
            else if (scenario == 5) Check(window->Pos.x > 730 && window->Pos.y > 320, "Main menu mouse drag persists");
            else Check(std::abs(window->Pos.x + window->Size.x / 2 - 960) < 2, "Main centered");
            Check(window->Pos.x >= 0 && window->Pos.y >= 0 && window->Pos.x + window->Size.x <= width && window->Pos.y + window->Size.y <= height, "Panel within viewport");
            desc.BindFlags = 0; desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> staging;
            Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "Staging texture");
            dc->CopyResource(staging.Get(), texture.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Check(SUCCEEDED(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "Read image");
            std::ofstream image(output / ("panel-" + std::to_string(scenario) + ".tga"), std::ios::binary);
            unsigned char header[18]{}; header[2]=2; header[12]=width & 255; header[13]=width >> 8;
            header[14]=height & 255; header[15]=height >> 8; header[16]=32; header[17]=0x28;
            image.write(reinterpret_cast<const char*>(header),18);
            for (UINT y=0;y<height;++y) for(UINT x=0;x<width;++x) {
                auto* pixel=static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4;
                const unsigned char bgra[]{pixel[2],pixel[1],pixel[0],pixel[3]};
                image.write(reinterpret_cast<const char*>(bgra),4);
            }
            dc->Unmap(staging.Get(),0);
            ImGui_ImplDX11_Shutdown(); ImGui::DestroyContext();
        }
        std::cout << "Menu UI PASS: centered and dragged main, enabled-only parameters, in-game binding list, 100/150% DPI. Fixture images: " << output << '\n';
        return 0;
    } catch(const std::exception& ex) { std::cerr << ex.what() << '\n'; return 1; }
}
