// Console3D (console3d.hpp): Direct3D 11, Windows only; elsewhere this file is empty.
#include "console3d.hpp"
#ifdef _WIN32
#include "console3d_shader.hpp"
#include <d3dcompiler.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace {
constexpr UINT shadow_side = 2048;
constexpr uint32_t largest = 2048; // Of the picture drawn: with four samples a pixel some 130 MB.
struct Constants { float turn[3][4], lens[4], lit[3][4], light[4], looks[512][4]; };

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(console3d::shader, sizeof console3d::shader - 1, "console3d", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
        if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
        return {};
    }
    return code;
}
struct Shaders { ComPtr<ID3DBlob> vs, shadow, ps; };
const Shaders& shaders() {
    static const Shaders once{compile("vs", "vs_4_0"), compile("vsShadow", "vs_4_0"), compile("ps", "ps_4_0")};
    return once;
}

Constants constants(const console_model::Model& model, const console_model::View& view) {
    Constants c{};
    const float cy = std::cos(view.yaw), sy = std::sin(view.yaw), cp = std::cos(view.pitch), sp = std::sin(view.pitch);
    const float turn[3][3]{{cy, 0, sy}, {sy * sp, cp, -cy * sp}, {-sy * cp, sp, cy * cp}};
    for (int i = 0; i < 3; ++i) std::copy(turn[i], turn[i] + 3, c.turn[i]);
    const float k = std::sqrt(console_model::camera * console_model::camera - 1) * view.zoom;
    c.lens[0] = c.lens[1] = k; c.lens[2] = console_model::camera; c.lens[3] = 0.5f / static_cast<float>(shadow_side);
    // The key lamp: high on the left, before the model; its map holds a sphere of one unit.
    float l[3]{-0.46f, 0.76f, 0.46f};
    const float n = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
    for (float& one : l) one /= n;
    const float flat = std::sqrt(l[0] * l[0] + l[2] * l[2]);
    const float right[3]{l[2] / flat, 0, -l[0] / flat};
    const float up[3]{l[1] * right[2] - l[2] * right[1], l[2] * right[0] - l[0] * right[2], l[0] * right[1] - l[1] * right[0]};
    for (int i = 0; i < 3; ++i) { c.lit[0][i] = right[i] * 0.495f; c.lit[1][i] = -up[i] * 0.495f; c.lit[2][i] = -l[i] * 0.495f; c.light[i] = l[i]; }
    c.lit[0][3] = c.lit[1][3] = c.lit[2][3] = 0.5f;
    for (size_t i = 0; i < model.materials.size() && i < 256; ++i) {
        const auto& m = model.materials[i];
        const float look[4]{m.r, m.g, m.b, m.rough};
        std::copy(look, look + 4, c.looks[i * 2]);
        c.looks[i * 2 + 1][0] = m.metal;
        c.looks[i * 2 + 1][1] = model.pixels.empty() ? -1.0f : static_cast<float>(m.texture);
    }
    return c;
}
}

bool console_model::decodeTextures(Model& model) {
    if (model.textures.empty()) return true;
    const HRESULT entered = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool done = [&] {
        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.GetAddressOf())))) return false;
        for (auto& bytes : model.textures) {
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            ComPtr<IWICFormatConverter> pixels;
            UINT width = 0, height = 0;
            if (FAILED(wic->CreateStream(stream.GetAddressOf())) || FAILED(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size()))) ||
                FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) || FAILED(decoder->GetFrame(0, frame.GetAddressOf())) ||
                FAILED(frame->GetSize(&width, &height)) || width != height || !width || width > largest_texture || (model.texture_side && width != model.texture_side) ||
                FAILED(wic->CreateFormatConverter(pixels.GetAddressOf())) || FAILED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
            model.texture_side = width;
            const size_t start = model.pixels.size(), size = size_t{width} * width * 4;
            model.pixels.resize(start + size);
            if (FAILED(pixels->CopyPixels(nullptr, width * 4, static_cast<UINT>(size), model.pixels.data() + start))) return false;
        }
        return true;
    }();
    if (SUCCEEDED(entered)) CoUninitialize();
    return done;
}

bool Console3D::compiled() { return shaders().vs && shaders().shadow && shaders().ps; }

bool Console3D::supported(ID3D11Device* device) {
    if (!device) return false;
    if (device != device_) { reset(); device_ = device; failed_ = !create(device); }
    return !failed_;
}

bool Console3D::create(ID3D11Device* device) {
    if (device->GetFeatureLevel() < D3D_FEATURE_LEVEL_10_0) return false;
    ComPtr<ID3D11Device1> device1;
    ComPtr<ID3D11DeviceContext> immediate;
    device->GetImmediateContext(immediate.GetAddressOf());
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf()))) || FAILED(immediate.As(&immediate_))) return false;
    // Its own pipeline state: Direct2D's (and video's) are never touched.
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    if (FAILED(device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, state_.GetAddressOf()))) return false;
    const auto& [vs, shadow, ps] = shaders();
    if (!vs || !shadow || !ps || FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertex_shader_.GetAddressOf())) ||
        FAILED(device->CreateVertexShader(shadow->GetBufferPointer(), shadow->GetBufferSize(), nullptr, shadow_shader_.GetAddressOf())) ||
        FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixel_shader_.GetAddressOf()))) return false;
    static_assert(sizeof(console_model::Vertex) == 40);
    const D3D11_INPUT_ELEMENT_DESC elements[]{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_UINT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    if (FAILED(device->CreateInputLayout(elements, 5, vs->GetBufferPointer(), vs->GetBufferSize(), layout_.GetAddressOf()))) return false;
    const CD3D11_BUFFER_DESC constants(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
    if (FAILED(device->CreateBuffer(&constants, nullptr, constants_.GetAddressOf()))) return false;
    CD3D11_SAMPLER_DESC sampler(D3D11_DEFAULT);
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device->CreateSamplerState(&sampler, inside_.GetAddressOf()))) return false;
    sampler = CD3D11_SAMPLER_DESC(D3D11_DEFAULT);
    sampler.Filter = D3D11_FILTER_ANISOTROPIC;
    sampler.MaxAnisotropy = 8;
    sampler.AddressU = sampler.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    if (FAILED(device->CreateSamplerState(&sampler, smooth_.GetAddressOf()))) return false;
    CD3D11_RASTERIZER_DESC rasterizer(D3D11_DEFAULT);
    rasterizer.CullMode = D3D11_CULL_NONE; // Both sides: the drawings' winding is not to be trusted.
    rasterizer.MultisampleEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rasterizer, rasterizer_.GetAddressOf()))) return false;
    rasterizer.SlopeScaledDepthBias = 2.0f;
    if (FAILED(device->CreateRasterizerState(&rasterizer, shadow_rasterizer_.GetAddressOf()))) return false;
    CD3D11_DEPTH_STENCIL_DESC depth(D3D11_DEFAULT);
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device->CreateDepthStencilState(&depth, depth_state_.GetAddressOf()))) return false;
    const CD3D11_TEXTURE2D_DESC shadow_map(DXGI_FORMAT_R32_TYPELESS, shadow_side, shadow_side, 1, 1, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    if (FAILED(device->CreateTexture2D(&shadow_map, nullptr, shadow_.GetAddressOf()))) return false;
    const CD3D11_DEPTH_STENCIL_VIEW_DESC write(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D32_FLOAT);
    const CD3D11_SHADER_RESOURCE_VIEW_DESC read(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R32_FLOAT);
    return SUCCEEDED(device->CreateDepthStencilView(shadow_.Get(), &write, shadow_depth_.GetAddressOf())) &&
           SUCCEEDED(device->CreateShaderResourceView(shadow_.Get(), &read, shadow_view_.GetAddressOf()));
}

void Console3D::reset() { *this = {}; }

bool Console3D::frame(uint32_t side, ID2D1DeviceContext* context) {
    if (bitmap_ && side == side_) return true;
    bitmap_.Reset(); target_view_.Reset(); depth_view_.Reset(); target_.Reset(); depth_.Reset(); resolved_.Reset();
    drawn_ = false; side_ = side; samples_ = 1;
    constexpr DXGI_FORMAT format = DXGI_FORMAT_B8G8R8A8_UNORM, deep = DXGI_FORMAT_D32_FLOAT;
    for (const UINT count : {4u, 2u}) {
        UINT colours = 0, depths = 0;
        if (SUCCEEDED(device_->CheckMultisampleQualityLevels(format, count, &colours)) && colours && SUCCEEDED(device_->CheckMultisampleQualityLevels(deep, count, &depths)) && depths) { samples_ = count; break; }
    }
    CD3D11_TEXTURE2D_DESC description(format, side, side, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    if (FAILED(device_->CreateTexture2D(&description, nullptr, resolved_.GetAddressOf()))) return false;
    description.SampleDesc.Count = samples_;
    description.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (samples_ == 1) target_ = resolved_;
    else if (FAILED(device_->CreateTexture2D(&description, nullptr, target_.GetAddressOf()))) return false;
    description.Format = deep;
    description.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device_->CreateRenderTargetView(target_.Get(), nullptr, target_view_.GetAddressOf())) || FAILED(device_->CreateTexture2D(&description, nullptr, depth_.GetAddressOf())) ||
        FAILED(device_->CreateDepthStencilView(depth_.Get(), nullptr, depth_view_.GetAddressOf()))) return false;
    ComPtr<IDXGISurface> surface;
    const D2D1_BITMAP_PROPERTIES1 properties{{format, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS_NONE, nullptr};
    if (FAILED(resolved_.As(&surface)) || FAILED(context->CreateBitmapFromDxgiSurface(surface.Get(), &properties, bitmap_.GetAddressOf()))) { bitmap_.Reset(); return false; }
    return true;
}

bool Console3D::upload(const std::shared_ptr<const console_model::Model>& model) {
    if (model_ == model && vertices_) return true;
    vertices_.Reset(); indices_.Reset(); pictures_.Reset(); model_.reset(); drawn_ = false;
    const CD3D11_BUFFER_DESC vertices(static_cast<UINT>(model->vertices.size() * sizeof(console_model::Vertex)), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    const CD3D11_BUFFER_DESC indices(static_cast<UINT>(model->indices.size() * sizeof(uint32_t)), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA corners{model->vertices.data(), 0, 0}, order{model->indices.data(), 0, 0};
    if (FAILED(device_->CreateBuffer(&vertices, &corners, vertices_.GetAddressOf())) || FAILED(device_->CreateBuffer(&indices, &order, indices_.GetAddressOf()))) return false;
    if (const UINT side = model->texture_side; !model->pixels.empty()) {
        const UINT count = static_cast<UINT>(model->textures.size());
        const CD3D11_TEXTURE2D_DESC description(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, side, side, count, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, 1, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS);
        ComPtr<ID3D11Texture2D> pictures;
        if (FAILED(device_->CreateTexture2D(&description, nullptr, pictures.GetAddressOf())) || FAILED(device_->CreateShaderResourceView(pictures.Get(), nullptr, pictures_.GetAddressOf()))) return false;
        D3D11_TEXTURE2D_DESC made{};
        pictures->GetDesc(&made);
        for (UINT i = 0; i < count; ++i) immediate_->UpdateSubresource(pictures.Get(), D3D11CalcSubresource(0, i, made.MipLevels), nullptr, model->pixels.data() + size_t{i} * side * side * 4, side * 4, 0);
        immediate_->GenerateMips(pictures_.Get());
    }
    model_ = model;
    return true;
}

ID2D1Bitmap1* Console3D::render(ID3D11Device* device, ID2D1DeviceContext* context, const std::shared_ptr<const console_model::Model>& model, const console_model::View& view) {
    if (!context || !model || model->indices.empty() || view.side < 8 || !supported(device)) return nullptr;
    // Twice as large as shown (its size settles in steps while the layout moves), so drawing it halves it: each pixel is then 16 samples.
    const auto side = std::min(largest, (static_cast<uint32_t>(view.side) + 7) / 8 * 16);
    if (!frame(side, context) || !upload(model)) return nullptr;
    if (drawn_ && view_ == view) return bitmap_.Get();
    ComPtr<ID3DDeviceContextState> previous;
    immediate_->SwapDeviceContextState(state_.Get(), previous.GetAddressOf());
    const auto values = constants(*model, view);
    immediate_->UpdateSubresource(constants_.Get(), 0, nullptr, &values, 0, 0);
    const UINT stride = sizeof(console_model::Vertex), offset = 0, count = static_cast<UINT>(model->indices.size());
    immediate_->IASetVertexBuffers(0, 1, vertices_.GetAddressOf(), &stride, &offset);
    immediate_->IASetIndexBuffer(indices_.Get(), DXGI_FORMAT_R32_UINT, 0);
    immediate_->IASetInputLayout(layout_.Get());
    immediate_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    immediate_->VSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    immediate_->PSSetConstantBuffers(0, 1, constants_.GetAddressOf());
    immediate_->OMSetDepthStencilState(depth_state_.Get(), 0);
    // The key lamp's shadow map, then the console.
    CD3D11_VIEWPORT viewport(0.0f, 0.0f, static_cast<float>(shadow_side), static_cast<float>(shadow_side));
    immediate_->ClearDepthStencilView(shadow_depth_.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    immediate_->OMSetRenderTargets(0, nullptr, shadow_depth_.Get());
    immediate_->RSSetViewports(1, &viewport);
    immediate_->RSSetState(shadow_rasterizer_.Get());
    immediate_->VSSetShader(shadow_shader_.Get(), nullptr, 0);
    immediate_->PSSetShader(nullptr, nullptr, 0);
    immediate_->DrawIndexed(count, 0, 0);
    const float clear[4]{};
    viewport.Width = viewport.Height = static_cast<float>(side);
    immediate_->ClearRenderTargetView(target_view_.Get(), clear);
    immediate_->ClearDepthStencilView(depth_view_.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    immediate_->OMSetRenderTargets(1, target_view_.GetAddressOf(), depth_view_.Get());
    immediate_->RSSetViewports(1, &viewport);
    immediate_->RSSetState(rasterizer_.Get());
    immediate_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    immediate_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    ID3D11ShaderResourceView* const views[]{shadow_view_.Get(), pictures_.Get()};
    ID3D11SamplerState* const samplers[]{inside_.Get(), smooth_.Get()};
    immediate_->PSSetShaderResources(0, 2, views);
    immediate_->PSSetSamplers(0, 2, samplers);
    immediate_->DrawIndexed(count, 0, 0);
    ID3D11ShaderResourceView* const none[2]{};
    immediate_->PSSetShaderResources(0, 2, none);
    immediate_->OMSetRenderTargets(0, nullptr, nullptr);
    if (samples_ > 1) immediate_->ResolveSubresource(resolved_.Get(), 0, target_.Get(), 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    immediate_->SwapDeviceContextState(previous.Get(), nullptr);
    view_ = view; drawn_ = true;
    return bitmap_.Get();
}
#endif
