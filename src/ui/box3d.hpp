#pragma once
// A game's box in real 3D (Big Box, big_box_view.hpp): the case or carton of box3d_model.hpp, its front, back and spine
// printed, turned in the hand. Drawn by Direct3D 11 on the renderer's own device (swap_chain.hpp) into a multisampled
// texture that Direct2D then draws like any bitmap: the faces are Direct2D bitmaps on the same device, so nothing is
// copied through the CPU. Windows, feature level 10 and up; the Mac draws the same with Metal (LaunchmeDrawBox); elsewhere
// the caller draws the flat case.
#include "box3d_model.hpp"
#ifdef _WIN32
#include <d2d1_1.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <cstdint>
#include <future>

class Box3D {
public:
    // Its shaders, made once for every device: over half a second, so a worker asks for them before the first frame (boot_video.cpp).
    static bool compiled();
    struct Faces {
        ID2D1Bitmap1* front = nullptr;
        ID2D1Bitmap1* back = nullptr;
        ID2D1Bitmap1* spine = nullptr;
        uint64_t front_version = 0, back_version = 0, spine_version = 0; // 0 = use faces_version.
    };
    Box3D() = default;
    ~Box3D() { reset(); }
    Box3D(const Box3D&) = delete;
    Box3D& operator=(const Box3D&) = delete;

    // Whether `device` can draw it (feature level 10_0 and up, shaders compiled); asked once a device.
    bool supported(ID3D11Device* device);
    // Draws the box into a picture of box3d::frame(pose) pixels (transparent round it, premultiplied) and returns it as a
    // bitmap of `context` (the same device), else null. The faces' Direct2D drawing is flushed first. The last picture is
    // returned again while nothing changed.
    ID2D1Bitmap1* render(ID3D11Device* device, ID2D1DeviceContext* context, const Faces& faces, const box3d::Pose& pose, uint64_t faces_version);
    bool pendingFilm() const { return film_job_.valid(); }
    // Device lost or the renderer's target rebuilt: everything goes.
    void reset();

private:
    template <typename T> using Ptr = Microsoft::WRL::ComPtr<T>;
    bool create(ID3D11Device* device);
    bool frame(uint32_t width, uint32_t height, ID2D1DeviceContext* context);
    bool shape(const box3d::Pose& pose);
    bool film(uint32_t seed);
    bool print(ID2D1Bitmap1* bitmap, int slot);

    ID3D11Device* device_ = nullptr; // Not owned: the renderer's (its lifetime bounds ours, reset() on loss).
    bool failed_ = false;
    Ptr<ID3D11DeviceContext1> immediate_;
    Ptr<ID3DDeviceContextState> state_;
    Ptr<ID3D11VertexShader> vertex_shader_;
    Ptr<ID3D11PixelShader> pixel_shader_;
    Ptr<ID3D11InputLayout> layout_;
    Ptr<ID3D11Buffer> constants_, vertices_;
    Ptr<ID3D11SamplerState> smooth_, tile_;
    Ptr<ID3D11RasterizerState> rasterizer_;
    Ptr<ID3D11DepthStencilState> depth_state_;
    Ptr<ID3D11BlendState> blend_;
    Ptr<ID3D11Texture2D> target_, depth_, resolved_;
    Ptr<ID3D11RenderTargetView> target_view_;
    Ptr<ID3D11DepthStencilView> depth_view_;
    Ptr<ID2D1Bitmap1> bitmap_;
    Ptr<ID3D11ShaderResourceView> views_[4]; // Front, back, spine, film: with smaller levels, so a turned face does not flicker.
    // One CPU job at a time. Rapid changes skip intermediate games, never wait on their film.
    std::future<std::vector<uint8_t>> film_job_;
    uint32_t pending_seed_ = 0;
    uint32_t width_ = 0, height_ = 0, samples_ = 1, count_ = 0, seed_ = 0;
    box3d::Pose shaped_, drawn_;
    uint64_t printed_ = 0, drawn_faces_ = 0;
    uint64_t printed_slots_[3]{};
    bool drawn_valid_ = false;
};
#endif
