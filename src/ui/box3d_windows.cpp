// Box3D (box3d.hpp): Direct3D 11, Windows only; elsewhere this file is empty.
#include "box3d.hpp"
#ifdef _WIN32
#include "box3d_shader.hpp"
#include <d2d1_1helper.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cstring>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {
ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    static const std::string source = std::string(box3d::hlsl_words) + box3d::body + box3d::hlsl_main;
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(source.data(), source.size(), "box3d", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                          code.GetAddressOf(), errors.GetAddressOf()))) {
        if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return {};
    }
    return code;
}
struct Shaders { ComPtr<ID3DBlob> vs, ps; };
const Shaders& shaders() {
    static const Shaders once{compile("vs", "vs_4_0"), compile("ps", "ps_4_0")};
    return once;
}
}

bool Box3D::compiled() { return shaders().vs && shaders().ps; }

bool Box3D::supported(ID3D11Device* device) {
    if (!device) return false;
    if (device != device_) { reset(); if (!create(device)) failed_ = true; }
    return !failed_;
}

bool Box3D::create(ID3D11Device* device) {
    device_ = device;
    failed_ = false;
    if (device->GetFeatureLevel() < D3D_FEATURE_LEVEL_10_0) return false;
    ComPtr<ID3D11Device1> device1;
    ComPtr<ID3D11DeviceContext> immediate;
    device->GetImmediateContext(immediate.GetAddressOf());
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf()))) || FAILED(immediate.As(&immediate_))) return false;
    // Its own pipeline state: Direct2D's (and video's) are never touched.
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    if (FAILED(device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, state_.GetAddressOf()))) return false;
    const auto& [vs, ps] = shaders(); // The box and what lies beside it have a Box3D each.
    if (!vs || !ps ||
        FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertex_shader_.GetAddressOf())) ||
        FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixel_shader_.GetAddressOf()))) return false;
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(elements, 3, vs->GetBufferPointer(), vs->GetBufferSize(), layout_.GetAddressOf()))) return false;
    D3D11_BUFFER_DESC constants{};
    constants.ByteWidth = sizeof(box3d::Constants);
    constants.Usage = D3D11_USAGE_DEFAULT;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&constants, nullptr, constants_.GetAddressOf()))) return false;
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_ANISOTROPIC;
    sampler.MaxAnisotropy = 8;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sampler, smooth_.GetAddressOf()))) return false;
    sampler.AddressU = sampler.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    if (FAILED(device->CreateSamplerState(&sampler, tile_.GetAddressOf()))) return false;
    // A closed shape: both sides are drawn and the depth test sorts them (no winding to keep).
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    rasterizer.MultisampleEnable = TRUE;
    rasterizer.AntialiasedLineEnable = FALSE;
    if (FAILED(device->CreateRasterizerState(&rasterizer, rasterizer_.GetAddressOf()))) return false;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device->CreateDepthStencilState(&depth, depth_state_.GetAddressOf()))) return false;
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device->CreateBlendState(&blend, blend_.GetAddressOf()))) return false;
    return true;
}

void Box3D::reset() {
    if (film_job_.valid()) film_job_.wait();
    film_job_ = {};
    pending_seed_ = 0;
    bitmap_.Reset();
    for (auto& view : views_) view.Reset();
    target_view_.Reset(); depth_view_.Reset();
    target_.Reset(); depth_.Reset(); resolved_.Reset();
    vertices_.Reset(); constants_.Reset(); smooth_.Reset(); tile_.Reset(); rasterizer_.Reset(); depth_state_.Reset(); blend_.Reset();
    layout_.Reset(); vertex_shader_.Reset(); pixel_shader_.Reset();
    state_.Reset(); immediate_.Reset();
    device_ = nullptr;
    failed_ = drawn_valid_ = false;
    width_ = height_ = count_ = seed_ = 0;
    samples_ = 1;
    printed_ = 0;
    printed_slots_[0] = printed_slots_[1] = printed_slots_[2] = 0;
    shaped_ = {};
}

bool Box3D::frame(uint32_t width, uint32_t height, ID2D1DeviceContext* context) {
    if (bitmap_ && width == width_ && height == height_) return true;
    bitmap_.Reset(); target_view_.Reset(); depth_view_.Reset(); target_.Reset(); depth_.Reset(); resolved_.Reset();
    drawn_valid_ = false;
    width_ = width; height_ = height;
    constexpr DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM;
    samples_ = 1;
    for (const UINT count : {8u, 4u, 2u}) {
        UINT quality = 0;
        if (SUCCEEDED(device_->CheckMultisampleQualityLevels(format, count, &quality)) && quality > 0) {
            UINT depth_quality = 0;
            if (SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, count, &depth_quality)) && depth_quality > 0) { samples_ = count; break; }
        }
    }
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width; description.Height = height;
    description.MipLevels = 1; description.ArraySize = 1;
    description.Format = format;
    description.SampleDesc = {1, 0};
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&description, nullptr, resolved_.GetAddressOf()))) return false;
    if (samples_ > 1) {
        description.SampleDesc = {samples_, 0};
        description.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(device_->CreateTexture2D(&description, nullptr, target_.GetAddressOf()))) return false;
    } else {
        target_ = resolved_;
    }
    if (FAILED(device_->CreateRenderTargetView(target_.Get(), nullptr, target_view_.GetAddressOf()))) return false;
    description.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    description.SampleDesc = {samples_, 0};
    description.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device_->CreateTexture2D(&description, nullptr, depth_.GetAddressOf())) ||
        FAILED(device_->CreateDepthStencilView(depth_.Get(), nullptr, depth_view_.GetAddressOf()))) return false;
    ComPtr<IDXGISurface> surface;
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(format, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(resolved_.As(&surface)) || FAILED(context->CreateBitmapFromDxgiSurface(surface.Get(), &properties, bitmap_.GetAddressOf()))) {
        bitmap_.Reset();
        return false;
    }
    return true;
}

bool Box3D::shape(const box3d::Pose& pose) {
    if (vertices_ && box3d::sameShape(shaped_, pose)) return true;
    vertices_.Reset();
    const auto made = box3d::shape(pose);
    D3D11_BUFFER_DESC description{};
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.ByteWidth = static_cast<UINT>(made.size() * sizeof(box3d::Vertex));
    description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    const D3D11_SUBRESOURCE_DATA data{made.data(), 0, 0};
    if (FAILED(device_->CreateBuffer(&description, &data, vertices_.GetAddressOf()))) return false;
    count_ = static_cast<uint32_t>(made.size());
    shaped_ = pose;
    return true;
}

namespace {
// A picture with smaller levels, empty; `from` (or `pixels`) goes into its largest.
bool levelled(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height, ID3D11Texture2D* from, const void* pixels, ComPtr<ID3D11ShaderResourceView>& view) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width; description.Height = height;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    description.SampleDesc = {1, 0};
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    description.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    if (view) {
        ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        if (SUCCEEDED(resource.As(&texture))) {
            D3D11_TEXTURE2D_DESC existing{};
            texture->GetDesc(&existing);
            if (existing.Width != width || existing.Height != height) texture.Reset();
        }
    }
    if (!texture) {
        if (FAILED(device->CreateTexture2D(&description, nullptr, texture.GetAddressOf()))) return false;
        view.Reset();
        if (FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) return false;
    }
    if (from) context->CopySubresourceRegion(texture.Get(), 0, 0, 0, 0, from, 0, nullptr);
    else context->UpdateSubresource(texture.Get(), 0, nullptr, pixels, width * 4, 0);
    context->GenerateMips(view.Get());
    return true;
}
}

bool Box3D::film(uint32_t seed) {
    if (views_[3] && seed_ == seed) return true;
    // Keep the full-resolution material during navigation. Only the CPU-generated creases change
    // with the game. The worker owns its input, and only the render thread touches Direct3D.
    if (views_[3]) {
        if (film_job_.valid() && film_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return true;
        if (!film_job_.valid() || pending_seed_ != seed) {
            pending_seed_ = seed;
            film_job_ = std::async(std::launch::async, [seed] { return box3d::film(seed); });
            return true;
        }
    }
    const auto pixels = views_[3] ? film_job_.get() : box3d::film(seed);
    if (!levelled(device_, immediate_.Get(), box3d::film_size, box3d::film_size, nullptr, pixels.data(), views_[3])) return false;
    seed_ = seed;
    return true;
}

bool Box3D::print(ID2D1Bitmap1* bitmap, int slot) {
    ComPtr<IDXGISurface> surface;
    ComPtr<ID3D11Texture2D> texture;
    if (!bitmap || FAILED(bitmap->GetSurface(surface.GetAddressOf())) || FAILED(surface.As(&texture))) return false;
    const auto size = bitmap->GetPixelSize();
    D3D11_TEXTURE2D_DESC description{};
    texture->GetDesc(&description);
    if (description.Width != size.width || description.Height != size.height || description.Format != DXGI_FORMAT_B8G8R8A8_UNORM) return false;
    return levelled(device_, immediate_.Get(), size.width, size.height, texture.Get(), nullptr, views_[slot]);
}

ID2D1Bitmap1* Box3D::render(ID3D11Device* device, ID2D1DeviceContext* context, const Faces& faces, const box3d::Pose& pose, uint64_t faces_version) {
    const auto size = box3d::frame(pose);
    if (!context || size.width < 8 || size.height < 8 || size.width > 8192 || size.height > 8192 || !supported(device)) return nullptr;
    const auto frame_width = static_cast<uint32_t>(size.width), frame_height = static_cast<uint32_t>(size.height);
    if (!frame(frame_width, frame_height, context) || !shape(pose)) return nullptr;
    if (drawn_valid_ && seed_ == pose.seed && faces_version == drawn_faces_ && pose == drawn_) return bitmap_.Get();

    // The faces were just drawn by Direct2D: its work goes to the device first.
    const uint64_t want[3] = {
        faces.front_version ? faces.front_version : faces_version,
        faces.back_version ? faces.back_version : faces_version,
        faces.spine_version ? faces.spine_version : faces_version,
    };
    const bool need_upload = printed_ != faces_version || !views_[0] || !views_[1] || !views_[2] ||
                             want[0] != printed_slots_[0] || want[1] != printed_slots_[1] || want[2] != printed_slots_[2];
    if (need_upload) context->Flush();
    if (!film(pose.seed)) return nullptr;
    if (need_upload) {
        ID2D1Bitmap1* const src[3] = {faces.front, faces.back, faces.spine};
        for (int slot = 0; slot < 3; ++slot) {
            if (!views_[slot] || printed_slots_[slot] != want[slot]) {
                if (!print(src[slot], slot)) return nullptr;
                printed_slots_[slot] = want[slot];
            }
        }
        printed_ = faces_version;
    }
    ComPtr<ID3DDeviceContextState> previous;
    immediate_->SwapDeviceContextState(state_.Get(), previous.GetAddressOf());
    const float clear[4]{0, 0, 0, 0};
    immediate_->ClearRenderTargetView(target_view_.Get(), clear);
    immediate_->ClearDepthStencilView(depth_view_.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    immediate_->OMSetRenderTargets(1, target_view_.GetAddressOf(), depth_view_.Get());
    immediate_->OMSetDepthStencilState(depth_state_.Get(), 0);
    immediate_->OMSetBlendState(blend_.Get(), nullptr, 0xffffffff);
    const D3D11_VIEWPORT viewport{0, 0, size.width, size.height, 0, 1};
    immediate_->RSSetViewports(1, &viewport);
    immediate_->RSSetState(rasterizer_.Get());
    const UINT stride = sizeof(box3d::Vertex), offset = 0;
    immediate_->IASetVertexBuffers(0, 1, vertices_.GetAddressOf(), &stride, &offset);
    immediate_->IASetInputLayout(layout_.Get());
    immediate_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    immediate_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    immediate_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    immediate_->VSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    immediate_->PSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    ID3D11SamplerState* samplers[]{smooth_.Get(), tile_.Get()};
    immediate_->PSSetSamplers(0, 2, samplers);
    ID3D11ShaderResourceView* views[]{views_[0].Get(), views_[1].Get(), views_[2].Get(), views_[3].Get()};
    immediate_->PSSetShaderResources(0, 4, views);
    for (const bool mirrored : {true, false}) { // In the floor, then itself.
        if (mirrored && pose.floor <= 0) continue;
        const auto constants = box3d::constants(pose, size, mirrored);
        immediate_->UpdateSubresource(constants_.Get(), 0, nullptr, &constants, 0, 0);
        immediate_->Draw(count_, 0);
    }
    ID3D11ShaderResourceView* none[4]{};
    immediate_->PSSetShaderResources(0, 4, none);
    immediate_->OMSetRenderTargets(0, nullptr, nullptr);
    if (samples_ > 1) immediate_->ResolveSubresource(resolved_.Get(), 0, target_.Get(), 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    immediate_->SwapDeviceContextState(previous.Get(), nullptr);
    drawn_ = pose;
    drawn_faces_ = faces_version;
    drawn_valid_ = true;
    return bitmap_.Get();
}
#endif
