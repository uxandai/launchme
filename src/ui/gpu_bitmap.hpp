#pragma once
// Pictures on the graphics card without a second copy in this process's memory. NVIDIA's driver keeps a system-memory copy
// of every ordinary Direct3D 11 texture (32 MB for one 4K picture); a texture created shareable has none, and it draws the
// same. So everything large the renderer uploads or copies into is made here; small ones, other targets (WIC, a device
// without DXGI) and a driver that refuses go the usual way. Linux draws with Skia: always the usual way.
#ifdef _WIN32
#include <d2d1_1.h>
#include <d2d1helper.h>
#include <wrl/client.h>
#else
#include <d2d1_1.h>
#include <launchme_d2d.h>
#endif

namespace gpu_bitmap {
// Below this a picture's own allocation costs about what the copy would.
inline constexpr UINT32 shared_from_bytes = 256 * 1024;
#ifdef _WIN32
// As ID2D1RenderTarget::CreateBitmap; `pixels` may be null (an empty one to copy into).
HRESULT create(ID2D1RenderTarget* target, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES& properties, ID2D1Bitmap** bitmap);
// As ID2D1DeviceContext::CreateBitmap, without a colour context (a bitmap to draw into: D2D1_BITMAP_OPTIONS_TARGET).
HRESULT create(ID2D1DeviceContext* context, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& properties, ID2D1Bitmap1** bitmap);

// A surface to draw one picture on, as CreateCompatibleRenderTarget at 96 DPI: draw with `context` between its BeginDraw
// and EndDraw, then use `bitmap`.
struct Surface {
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> context;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
};
HRESULT surface(ID2D1RenderTarget* target, D2D1_SIZE_U size, Surface& out);
#ifdef LAUNCHME_UI_TEST
inline int shared_for_test = 0; // How many were made shareable.
#endif
#else
inline HRESULT create(ID2D1RenderTarget* target, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES& properties, ID2D1Bitmap** bitmap) {
    return target->CreateBitmap(size, pixels, pitch, properties, bitmap);
}
inline HRESULT create(ID2D1DeviceContext* context, D2D1_SIZE_U size, const void* pixels, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& properties, ID2D1Bitmap1** bitmap) {
    return context->CreateBitmap(size, pixels, pitch, properties, bitmap);
}
#endif
inline HRESULT create(ID2D1RenderTarget* target, D2D1_SIZE_U size, const D2D1_BITMAP_PROPERTIES& properties, ID2D1Bitmap** bitmap) {
    return create(target, size, nullptr, 0, properties, bitmap);
}
}
