// Pictures of a console of Gablota's pack, as the launcher draws it: preview <model.lmc> <side> (<out.bgra> <yaw> <pitch>)...
// Each is <side> pixels square, premultiplied BGRA, twice as large as it is meant to be shown.
#include "../../src/ui/console3d.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

using Microsoft::WRL::ComPtr;

int main(int argc, char** argv) {
    if (argc < 6) return 2;
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    const auto model = console_model::parse(bytes);
    if (!model || !console_model::decodeTextures(*model)) { std::puts("not a model"); return 3; }
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> immediate;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<ID2D1Device> drawer;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, immediate.GetAddressOf())) ||
        FAILED(device.As(&dxgi)) || FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) || FAILED(factory->CreateDevice(dxgi.Get(), drawer.GetAddressOf())) ||
        FAILED(drawer->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.GetAddressOf()))) return 4;
    Console3D console;
    const int side = std::atoi(argv[2]);
    for (int i = 3; i + 2 < argc; i += 3) {
        const auto start = std::chrono::steady_clock::now();
        if (!console.render(device.Get(), context.Get(), model, {side / 2, static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2]))})) { std::puts("not drawn"); return 5; }
        D3D11_TEXTURE2D_DESC d{};
        console.texture()->GetDesc(&d);
        d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> copy;
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(device->CreateTexture2D(&d, nullptr, copy.GetAddressOf()))) return 6;
        immediate->CopyResource(copy.Get(), console.texture());
        if (FAILED(immediate->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return 7;
        std::printf("%s %u px, %.1f ms\n", argv[1], d.Width, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        std::ofstream out(argv[i], std::ios::binary);
        for (UINT y = 0; y < d.Height; ++y) out.write(static_cast<const char*>(map.pData) + static_cast<size_t>(y) * map.RowPitch, static_cast<std::streamsize>(d.Width) * 4);
        immediate->Unmap(copy.Get(), 0);
    }
}
