// The GPU behind every window on macOS: Metal (src/mac/render), in place of src/linux/window/gpu.cpp.
//   LAUNCHME_VSYNC=0        shows frames at once.
//   LAUNCHME_GPU_DEBUG=1    frames shown per second and the time a present takes.
#include "../../linux/window/window_internal.hpp"
#include "../../linux/window/gpu.hpp"
#include "../../linux/gfx/gfx_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace lm_window::detail::gpu {
Backend backend() {
    static const bool metal = lm_impeller::tryHeadless();
    if (!metal) { static const bool told = (std::fprintf(stderr, "launchme gpu: no Metal: windows stay blank\n"), true); (void)told; }
    return Backend::none; // Neither Vulkan nor OpenGL: window.cpp asks SDL for plain windows, which get a Metal layer.
}
SDL_WindowFlags windowFlags() { backend(); return SDL_WINDOW_METAL; }
void created(Window*) {}
void release(Window* target) { if (target) lm_impeller::releaseWindow(target->sdl); }
void shutdown() { lm_impeller::shutdown(); }
} // namespace lm_window::detail::gpu

using namespace lm_window::detail;

namespace lm_gfx {
bool presentWindow(HWND handle) {
    Window* target = window(handle);
    if (!target) return false;
    static const bool debug = std::getenv("LAUNCHME_GPU_DEBUG") != nullptr;
    const uint64_t started = debug ? SDL_GetTicksNS() : 0;
    const bool shown = lm_impeller::present(target->sdl);
    if (debug) {
        static uint64_t since = SDL_GetTicksNS(), frames = 0, spent = 0;
        const uint64_t now = SDL_GetTicksNS();
        ++frames;
        spent += now - started;
        if (now - since >= 5'000'000'000ull) {
            std::fprintf(stderr, "launchme gpu: %.1f frames per second, %.2f ms a present\n", frames * 1e9 / static_cast<double>(now - since), spent / 1e6 / static_cast<double>(frames));
            since = now;
            frames = spent = 0;
        }
    }
    return shown;
}

void windowPixelSize(HWND handle, UINT32& width, UINT32& height) {
    width = height = 0;
    Window* target = window(handle);
    if (!target) return;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(target->sdl, &w, &h);
    width = static_cast<UINT32>(std::max(0, w));
    height = static_cast<UINT32>(std::max(0, h));
}

std::shared_ptr<lm_impeller::Canvas> windowCanvas(HWND handle, int width, int height) {
    Window* target = window(handle);
    return target && width > 0 && height > 0 ? lm_impeller::beginFrame(target->sdl, width, height) : nullptr;
}
} // namespace lm_gfx
