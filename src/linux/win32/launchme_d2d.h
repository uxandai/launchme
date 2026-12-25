#pragma once
// Linux only: what this port of Direct2D (src/linux/gfx) adds for drawing that the Direct2D way
// would make expensive on Impeller.
#include "d2d1.h"
#include <cstdint>

#ifdef __APPLE__
// The frame drawn so far through the CRT shader (crt_filter::Constants, 16 floats); the last call of a frame.
bool LaunchmeScreenFilter(ID2D1RenderTarget* target, const float* constants);
// A game's box in 3D (src/ui/box3d_model.hpp) into `into`, a bitmap of box3d::frame(pose) pixels; `faces`: front, back and
// spine, `version` changes when they do. False: no GPU.
namespace box3d { struct Pose; }
bool LaunchmeDrawBox(const box3d::Pose& pose, ID2D1Bitmap* const (&faces)[3], uint64_t version, ID2D1Bitmap* into, int slot = 0);
#endif

// Frosted glass without copying the target: on Impeller, CopyFromRenderTarget renders everything
// drawn so far into a texture. LaunchmeFrostCapture remembers what `target` holds now (no clip or
// layer pushed, as CopyFromRenderTarget asks); LaunchmeFrostDraw lays that over, blurred by
// `sigma` device pixels, within `bounds` (device pixels) and the clips and layers pushed since,
// at `opacity`. Both false when the target cannot (then the copy is the way).
bool LaunchmeFrostCapture(ID2D1RenderTarget* target);
bool LaunchmeFrostDraw(ID2D1RenderTarget* target, const D2D1_RECT_F& bounds, float sigma, float opacity);
// The window's previous frame into `bitmap` (of its size), until this frame's EndDraw: its recording is drawn once
// more, so nothing is copied while nothing changes. False: none, or another size.
bool LaunchmeLastFrame(ID2D1RenderTarget* target, ID2D1Bitmap* bitmap);
// Tryb TV's 5-tap Catmull-Rom + CAS background upscaler (src/linux/impeller/shaders/upscale.frag).
bool LaunchmeUpscaleDraw(ID2D1RenderTarget* target, ID2D1Bitmap* bitmap, const D2D1_RECT_F& dest, float opacity);
