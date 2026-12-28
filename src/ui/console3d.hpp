#pragma once
// Draws a console of Gablota (console_model.hpp) lit in a studio, by Direct3D 11 on the renderer's own device, multisampled and
// at up to twice its size, into a bitmap of Direct2D's. Windows, feature level 10 and up; elsewhere the pack's pictures
// (<name>.png, the same drawing at rest) stand in.
#include "console_model.hpp"
#ifdef _WIN32
#include <d2d1_1.h>
#include <d3d11_1.h>
#include <wrl/client.h>

class Console3D {
public:
    // Its shaders, made once for every device: tens of milliseconds, so a worker asks for them before the first frame (boot_video.cpp).
    static bool compiled();
    // Whether `device` can draw it; asked once a device.
    bool supported(ID3D11Device* device);
    // The model in a square of `side` pixels (the bitmap itself is larger), transparent round it, premultiplied; null when it
    // could not be drawn. The last picture is returned again while nothing changed.
    ID2D1Bitmap1* render(ID3D11Device* device, ID2D1DeviceContext* context, const std::shared_ptr<const console_model::Model>& model, const console_model::View& view);
    ID3D11Texture2D* texture() const { return resolved_.Get(); } // For tools/consoles/preview.cpp.
    void reset();

private:
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    bool create(ID3D11Device* device);
    bool frame(uint32_t side, ID2D1DeviceContext* context);
    bool upload(const std::shared_ptr<const console_model::Model>& model);
    ID3D11Device* device_ = nullptr;
    bool failed_ = false, drawn_ = false;
    uint32_t side_ = 0, samples_ = 1;
    std::shared_ptr<const console_model::Model> model_;
    console_model::View view_;
    Ptr<ID3D11DeviceContext1> immediate_;
    Ptr<ID3DDeviceContextState> state_;
    Ptr<ID3D11VertexShader> vertex_shader_, shadow_shader_;
    Ptr<ID3D11PixelShader> pixel_shader_;
    Ptr<ID3D11InputLayout> layout_;
    Ptr<ID3D11SamplerState> inside_, smooth_;
    Ptr<ID3D11ShaderResourceView> pictures_;
    Ptr<ID3D11RasterizerState> rasterizer_, shadow_rasterizer_;
    Ptr<ID3D11DepthStencilState> depth_state_;
    Ptr<ID3D11Buffer> vertices_, indices_, constants_;
    Ptr<ID3D11Texture2D> target_, depth_, resolved_, shadow_;
    Ptr<ID3D11RenderTargetView> target_view_;
    Ptr<ID3D11DepthStencilView> depth_view_, shadow_depth_;
    Ptr<ID3D11ShaderResourceView> shadow_view_;
    Ptr<ID2D1Bitmap1> bitmap_;
};
#endif
