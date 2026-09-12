#include "look_pipeline.hpp"
#include "look_settings.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <vector>
#include <wrl/client.h>

#include "look_fresh_cs.h"

using namespace deadlock_mvm;
using Microsoft::WRL::ComPtr;
void Check(bool value, const char *message) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
int main() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL feature{};
    auto creation = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_DEBUG,
                                      nullptr, 0, D3D11_SDK_VERSION, &device, &feature, &context);
    if (creation == DXGI_ERROR_SDK_COMPONENT_MISSING) {
        std::puts("D3D11 debug runtime unavailable; WARP image assertions still run.");
        creation = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                     &device, &feature, &context);
    }
    Check(SUCCEEDED(creation), "WARP device");
    LookPipeline pipeline;
    Check(pipeline.Initialize(device.Get()), "pipeline initialize");
    constexpr UINT side = 64;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = td.Height = side;
    td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;
    Check(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &texture)), "test texture");
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &staging)), "staging");
    std::vector<UINT> input(side * side, 0xff808080);
    auto upload = [&]() { context->UpdateSubresource(texture.Get(), 0, nullptr, input.data(), side * 4, 0); };
    auto read = [&]() {
        context->CopyResource(staging.Get(), texture.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)), "readback");
        std::vector<UINT> result(side * side);
        for (UINT y = 0; y < side; ++y)
            memcpy(result.data() + y * side, static_cast<const char *>(map.pData) + y * map.RowPitch,
                   side * 4);
        context->Unmap(staging.Get(), 0);
        return result;
    };
    LookSettings s{};
    s.enabled = 1;
    upload();
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Bypassed,
          "neutral bypass");
    Check(read() == input, "neutral bit identity");
    // Depth of field must run even with neutral grading, and must blur a hard
    // edge when the sampled depth is far from the focus plane.
    D3D11_TEXTURE2D_DESC dd = td;
    dd.Format = DXGI_FORMAT_R32_FLOAT;
    dd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.CPUAccessFlags = 0;
    ComPtr<ID3D11Texture2D> depthTexture;
    ComPtr<ID3D11ShaderResourceView> depthSrv;
    Check(SUCCEEDED(device->CreateTexture2D(&dd, nullptr, &depthTexture)), "dof depth texture");
    Check(SUCCEEDED(device->CreateShaderResourceView(depthTexture.Get(), nullptr, &depthSrv)),
          "dof depth srv");
    std::vector<float> farDepth(side * side, 0.0F);
    context->UpdateSubresource(depthTexture.Get(), 0, nullptr, farDepth.data(), side * 4, 0);
    for (UINT y = 0; y < side; ++y)
        for (UINT x = 0; x < side; ++x)
            input[y * side + x] = x < side / 2 ? 0xff000000u : 0xffffffffu;
    upload();
    LookSettings neutral{};
    neutral.enabled = 1;
    LookDofParameters dof{true, 1.0F, 4.0F, 16.0F};
    Check(pipeline.Process(context.Get(), texture.Get(), neutral, 1, &dof, depthSrv.Get()) ==
              LookProcessStatus::Applied,
          "depth of field applies with neutral grading");
    Check(read() != input, "depth of field changes a defocused edge");
    input.assign(side * side, 0xff808080);
    upload();
    s.exposure = 1;
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "exposure applied");
    auto exposed = read();
    Check((exposed[0] & 255) >= 175 && (exposed[0] & 255) <= 177, "exposure linear domain reference");
    Check(pipeline.SourceTexture() != nullptr, "pre-effect source available");
    pipeline.RestoreSource(context.Get(), texture.Get());
    Check(read() == input, "source recovery");
    Check(pipeline.RecoverRepeatedSource(context.Get(), texture.Get(), false), "raw scene cache");
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "repeat first process");
    pipeline.SavePresentedImage(context.Get(), texture.Get());
    Check(pipeline.RecoverRepeatedSource(context.Get(), texture.Get(), true), "repeat recovery");
    Check(read() == input, "repeated image restores raw bit exact");
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "repeat process");
    Check(read() == exposed, "repeat no compounded exposure");
    pipeline.SavePresentedImage(context.Get(), texture.Get());
    input.assign(side * side, 0xff404040);
    upload();
    Check(pipeline.RecoverRepeatedSource(context.Get(), texture.Get(), true),
          "world animation with same camera");
    Check(read() == input, "new scene retained on camera repeat");
    s = LookSettings{};
    s.enabled = 1;
    s.lut_size = 2;
    s.lut_intensity = 1;
    std::vector<float> identity;
    for (int b = 0; b < 2; ++b)
        for (int g = 0; g < 2; ++g)
            for (int r = 0; r < 2; ++r) {
                identity.push_back(static_cast<float>(r));
                identity.push_back(static_cast<float>(g));
                identity.push_back(static_cast<float>(b));
            }
    Check(pipeline.PrepareLut(device.Get(), identity.data(), 2), "identity LUT upload");
    upload();
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied, "LUT applied");
    auto lutOutput = read();
    Check(lutOutput == input, "identity LUT bit identity");
    identity[0] = NAN;
    Check(!pipeline.PrepareLut(device.Get(), identity.data(), 2), "invalid LUT rejected");
    upload();
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "last valid LUT preserved");
    Check(read() == input, "last valid LUT identity preserved");
    s = LookSettings{};
    s.enabled = 1;
    s.grain_strength = .2f;
    input.assign(side * side, 0xff808080);
    upload();
    pipeline.Process(context.Get(), texture.Get(), s, 123);
    auto grain = read();
    upload();
    pipeline.Process(context.Get(), texture.Get(), s, 123);
    Check(read() == grain, "grain deterministic same key");
    upload();
    pipeline.Process(context.Get(), texture.Get(), s, 124);
    Check(read() != grain, "grain changes authoritative key");
    s = LookSettings{};
    s.enabled = 1;
    s.bloom_intensity = 1;
    s.bloom_threshold = .5f;
    s.bloom_radius = 2;
    input.assign(side * side, 0xff000000);
    for (UINT y = 28; y < 36; ++y)
        for (UINT x = 28; x < 36; ++x)
            input[y * side + x] = 0xffffffff;
    upload();
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "bloom applied");
    auto bloomed = read();
    Check((bloomed[32 * side + 26] & 255) > 0, "bloom spreads bright source");
    Check((bloomed[0] & 255) == 0, "bloom does not add uniform haze");
    input.assign(side * side, 0xff202020);
    upload();
    s.bloom_knee = 0;
    pipeline.Process(context.Get(), texture.Get(), s, 1);
    Check(read() == input, "below threshold does not bloom");
    D3D11_VIEWPORT vp{3, 4, 17, 19, .2f, .8f};
    context->RSSetViewports(1, &vp);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
    upload();
    pipeline.Process(context.Get(), texture.Get(), s, 1);
    UINT count = 1;
    D3D11_VIEWPORT actual{};
    context->RSGetViewports(&count, &actual);
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    context->IAGetPrimitiveTopology(&topology);
    Check(count == 1 && memcmp(&vp, &actual, sizeof(vp)) == 0 &&
              topology == D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP,
          "viewport and topology restored");
    // A false game occlusion predicate must not suppress our draws, and must survive them.
    D3D11_QUERY_DESC qd{D3D11_QUERY_OCCLUSION_PREDICATE, 0};
    ComPtr<ID3D11Predicate> predicate;
    Check(SUCCEEDED(device->CreatePredicate(&qd, &predicate)), "predicate creation");
    context->Begin(predicate.Get());
    context->End(predicate.Get());
    context->Flush();
    BOOL visible = TRUE;
    HRESULT queryResult = S_FALSE;
    for (int retry = 0; retry < 1000 && queryResult == S_FALSE; ++retry) {
        queryResult = context->GetData(predicate.Get(), &visible, sizeof(visible), 0);
        if (queryResult == S_FALSE)
            Sleep(1);
    }
    Check(queryResult == S_OK && !visible, "false occlusion predicate fixture");

    D3D11_BUFFER_DESC ub{};
    ub.ByteWidth = 16;
    ub.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Buffer> gameBuffer;
    Check(SUCCEEDED(device->CreateBuffer(&ub, nullptr, &gameBuffer)), "game UAV buffer");
    D3D11_UNORDERED_ACCESS_VIEW_DESC uv{};
    uv.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uv.Format = DXGI_FORMAT_R32_UINT;
    uv.Buffer.NumElements = 4;
    ComPtr<ID3D11UnorderedAccessView> gameUav;
    Check(SUCCEEDED(device->CreateUnorderedAccessView(gameBuffer.Get(), &uv, &gameUav)), "game UAV");
    ComPtr<ID3D11RenderTargetView> gameRtv;
    Check(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &gameRtv)), "game RTV");
    context->OMSetRenderTargetsAndUnorderedAccessViews(1, gameRtv.GetAddressOf(), nullptr, 1, 1,
                                                       gameUav.GetAddressOf(), nullptr);
    s = LookSettings{};
    s.enabled = 1;
    s.exposure = 1;
    input.assign(side * side, 0xff808080);
    upload();
    context->SetPredication(predicate.Get(), FALSE);
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "process with predicate/UAV");
    ComPtr<ID3D11Predicate> restoredPredicate;
    BOOL predicateValue = TRUE;
    context->GetPredication(&restoredPredicate, &predicateValue);
    Check(restoredPredicate.Get() == predicate.Get() && predicateValue == FALSE, "predicate restored");
    ComPtr<ID3D11UnorderedAccessView> restoredUav;
    context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 1, 1, &restoredUav);
    Check(restoredUav.Get() == gameUav.Get(), "output UAV restored");
    context->SetPredication(nullptr, FALSE);
    auto predicatedOutput = read();
    Check(predicatedOutput[0] == exposed[0], "false predicate does not suppress effect");
    context->SetPredication(predicate.Get(), FALSE);
    pipeline.RestoreSource(context.Get(), texture.Get());
    context->SetPredication(nullptr, FALSE);
    Check(read() == input, "comparison source restore ignores game predicate");
    context->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11UnorderedAccessView *noGameUav = nullptr;
    context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 1, 1, &noGameUav, nullptr);
    // Compute shader/resources/UAV are restored by the repeated-Present recovery path.
    ComPtr<ID3D11ComputeShader> gameCs;
    Check(SUCCEEDED(device->CreateComputeShader(g_look_fresh_cs, sizeof(g_look_fresh_cs), nullptr, &gameCs)),
          "compute fixture shader");
    context->CSSetShader(gameCs.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(0, 1, gameUav.GetAddressOf(), nullptr);
    D3D11_TEXTURE2D_DESC sr{};
    sr.Width = sr.Height = 1;
    sr.ArraySize = sr.MipLevels = sr.SampleDesc.Count = 1;
    sr.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sr.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> gameInput;
    ComPtr<ID3D11ShaderResourceView> gameSrv;
    Check(SUCCEEDED(device->CreateTexture2D(&sr, nullptr, &gameInput)) &&
              SUCCEEDED(device->CreateShaderResourceView(gameInput.Get(), nullptr, &gameSrv)),
          "compute fixture input");
    ID3D11ShaderResourceView *csViews[]{gameSrv.Get(), gameSrv.Get()};
    context->CSSetShaderResources(0, 2, csViews);
    upload();
    context->SetPredication(predicate.Get(), FALSE);
    Check(pipeline.RecoverRepeatedSource(context.Get(), texture.Get(), false), "compute fixture fresh cache");
    pipeline.Process(context.Get(), texture.Get(), s, 1);
    pipeline.SavePresentedImage(context.Get(), texture.Get());
    Check(pipeline.RecoverRepeatedSource(context.Get(), texture.Get(), true), "compute fixture recovery");
    context->GetPredication(&restoredPredicate, &predicateValue);
    Check(restoredPredicate.Get() == predicate.Get() && predicateValue == FALSE,
          "fresh/cache/recover preserve predicate");
    context->SetPredication(nullptr, FALSE);
    Check(read() == input, "fresh/cache/recover ignore false predicate for copies");
    ComPtr<ID3D11ComputeShader> restoredCs;
    context->CSGetShader(&restoredCs, nullptr, nullptr);
    ComPtr<ID3D11UnorderedAccessView> restoredCsUav;
    context->CSGetUnorderedAccessViews(0, 1, &restoredCsUav);
    ID3D11ShaderResourceView *restoredSrvs[2]{};
    context->CSGetShaderResources(0, 2, restoredSrvs);
    Check(restoredCs.Get() == gameCs.Get() && restoredCsUav.Get() == gameUav.Get() &&
              restoredSrvs[0] == gameSrv.Get() && restoredSrvs[1] == gameSrv.Get(),
          "compute shader UAV and SRV restoration");
    for (auto *view : restoredSrvs)
        if (view)
            view->Release();
    pipeline.ResetSizeResources();
    Check(pipeline.SourceTexture() == nullptr, "resize releases resources");
    upload();
    Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
          "resize recreates resources");
    pipeline.Reset();
    Check(pipeline.Initialize(device.Get()), "device reset recreation");
    identity[0] = 0;
    Check(pipeline.PrepareLut(device.Get(), identity.data(), 2), "LUT restore after device reset");
    s = LookSettings{};
    s.enabled = 1;
    s.lut_size = 2;
    s.lut_intensity = 1;
    for (auto format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                        DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB}) {
        D3D11_TEXTURE2D_DESC color{};
        color.Width = color.Height = side;
        color.MipLevels = color.ArraySize = color.SampleDesc.Count = 1;
        color.Format = format;
        color.BindFlags = D3D11_BIND_RENDER_TARGET;
        texture.Reset();
        staging.Reset();
        Check(SUCCEEDED(device->CreateTexture2D(&color, nullptr, &texture)), "color domain texture");
        color.BindFlags = 0;
        color.Usage = D3D11_USAGE_STAGING;
        color.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(SUCCEEDED(device->CreateTexture2D(&color, nullptr, &staging)), "color domain staging");
        for (UINT i = 0; i < side * side; ++i)
            input[i] = 0xff000000 | (i % 256) | (((i * 7) % 256) << 8) | (((i * 13) % 256) << 16);
        upload();
        Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Applied,
              "RGBA/BGRA UNORM/SRGB view processing");
        auto ramp = read();
        for (size_t i = 0; i < ramp.size(); ++i)
            for (UINT shift = 0; shift < 32; shift += 8)
                Check(std::abs(static_cast<int>((ramp[i] >> shift) & 255) -
                               static_cast<int>((input[i] >> shift) & 255)) <= 1,
                      "no gamma shift in color ramp");
        s.lut_size = 3;
        upload();
        Check(pipeline.Process(context.Get(), texture.Get(), s, 1) == LookProcessStatus::Failed,
              "unavailable LUT fails visibly");
        Check(read() == input, "unavailable LUT preserves source");
        s.lut_size = 2;
    }
    ComPtr<ID3D11InfoQueue> info;
    if (SUCCEEDED(device.As(&info))) {
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i) {
            SIZE_T bytes = 0;
            info->GetMessage(i, nullptr, &bytes);
            std::vector<char> storage(bytes);
            auto *message = reinterpret_cast<D3D11_MESSAGE *>(storage.data());
            Check(SUCCEEDED(info->GetMessage(i, message, &bytes)), "debug message read");
            if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
                std::fprintf(stderr, "D3D11: %s\n", message->pDescription);
                Check(false, "D3D11 debug runtime warning/error");
            }
        }
        std::puts("D3D11 debug runtime: no warnings/errors.");
    }
    std::puts("WARP Reshade: neutral, linear exposure, LUT, bloom, grain, freshness, state and lifecycle "
              "passed. Synthetic evidence only.");
    return 0;
}
