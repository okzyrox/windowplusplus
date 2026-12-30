#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_bgfx.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

namespace wpp::gfx { // Begin WPP::GFX Namespace
namespace { // Begin Global Namespace

constexpr bgfx::TextureFormat::Enum COLOR_FORMAT = bgfx::TextureFormat::BGRA8; // Same order as the canvas

int surfaceCount = 0;

bool StartBGFX(const BGFXOptions& options) {
    // Calling this before init stops bgfx making its own render thread.
    // Frames are then finished when bgfx::frame returns, instead of being a few behind.
    // A bit hacky, although allows for the same usage of wpp for its custom behaviour.
    bgfx::renderFrame();

    bgfx::Init init;
    init.type = options.renderer;
    init.fallback = options.renderer == bgfx::RendererType::Count;
    init.swapChain.nwh = nullptr; // Without a window
    init.swapChain.width = 0;
    init.swapChain.height = 0;
    init.reset = BGFX_RESET_NONE;
    return bgfx::init(init);
}

uint64_t GetSampleFlags(int samples) {
    if (samples >= 16) {
        return BGFX_TEXTURE_RT_MSAA_X16;
    }
    if (samples >= 8) {
        return BGFX_TEXTURE_RT_MSAA_X8;
    }
    if (samples >= 4) {
        return BGFX_TEXTURE_RT_MSAA_X4;
    }

    return samples >= 2 ? BGFX_TEXTURE_RT_MSAA_X2 : BGFX_TEXTURE_RT;
}

bgfx::TextureFormat::Enum FindDepthFormat(uint64_t flags) {
    // Some GPUs dont support the most ideal of formats for wpp
    // i.e my AMD card on VK..
    for (auto format : { bgfx::TextureFormat::D24S8, bgfx::TextureFormat::D32FS8, bgfx::TextureFormat::D32F }) {
        if (bgfx::isTextureValid(0, false, 1, format, flags)) {
            return format;
        }
    }

    return bgfx::TextureFormat::D16;
}

} // End Global Namespace

struct BGFXSurface {
    int views = 1;
    uint64_t sampleFlags = BGFX_TEXTURE_RT;
    bgfx::FrameBufferHandle target = BGFX_INVALID_HANDLE; // What the app draws to
    bgfx::TextureHandle color = BGFX_INVALID_HANDLE; // Part of the target
    bgfx::TextureHandle readable = BGFX_INVALID_HANDLE; // Targets cant be read directly
    std::vector<uint32_t> pixels; // Only for when it cant go straight to the canvas
    int width = 0;
    int height = 0;

    void FreeTargets() {
        if (bgfx::isValid(target)) {
            bgfx::destroy(target); // With its textures
        }
        if (bgfx::isValid(readable)) {
            bgfx::destroy(readable);
        }

        target = BGFX_INVALID_HANDLE;
        color = BGFX_INVALID_HANDLE;
        readable = BGFX_INVALID_HANDLE;
        width = 0;
        height = 0;
    }

    bool ResizeTargets(int w, int h) {
        if (width == w && height == h) {
            return true;
        }

        FreeTargets();
        int limit = int(bgfx::getCaps()->limits.maxTextureSize);
        if (w > limit || h > limit) {
            return false;
        }

        uint16_t tw = uint16_t(w);
        uint16_t th = uint16_t(h);
        color = bgfx::createTexture2D(tw, th, false, 1, COLOR_FORMAT, sampleFlags | BGFX_SAMPLER_UVW_CLAMP);
        uint64_t depthFlags = sampleFlags | BGFX_TEXTURE_RT_WRITE_ONLY;
        bgfx::TextureHandle depth = bgfx::createTexture2D(tw, th, false, 1, FindDepthFormat(depthFlags), depthFlags);
        readable = bgfx::createTexture2D(tw, th, false, 1, COLOR_FORMAT, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);

        bgfx::TextureHandle parts[] = { color, depth };
        if (bgfx::isValid(color) && bgfx::isValid(depth)) {
            target = bgfx::createFrameBuffer(2, parts, true);
        }

        if (!bgfx::isValid(target) || !bgfx::isValid(readable)) {
            if (!bgfx::isValid(target)) {
                for (bgfx::TextureHandle part : parts) {
                    if (bgfx::isValid(part)) {
                        bgfx::destroy(part);
                    }
                }
            }

            FreeTargets();
            return false;
        }

        width = w;
        height = h;
        return true;
    }
};

/// BGFX: Surfaces
BGFXSurface* CreateBGFXSurface(const BGFXOptions& options) {
    if (surfaceCount == 0 && !StartBGFX(options)) {
        return nullptr;
    }

    int views = std::max(options.views, 1);
    bool usable = views < int(bgfx::getCaps()->limits.maxViews);
    BGFXSurface* s = usable ? new (std::nothrow) BGFXSurface : nullptr;

    if (!s) {
        if (surfaceCount == 0) {
            bgfx::shutdown();
        }
        return nullptr;
    }

    s->views = views;
    s->sampleFlags = GetSampleFlags(options.samples);
    ++surfaceCount;
    return s;
}

void DestroyBGFXSurface(BGFXSurface* surface) {
    if (!surface) {
        return;
    }

    surface->FreeTargets();
    delete surface;

    if (--surfaceCount == 0) {
        bgfx::shutdown();
    }
}

/// BGFX: Drawing
bool BeginBGFX(BGFXSurface* surface, const Canvas& canvas) {
    if (!surface || canvas.width <= 0 || canvas.height <= 0 || !surface->ResizeTargets(canvas.width, canvas.height)) {
        return false;
    }

    for (int i = 0; i < surface->views; ++i) {
        bgfx::setViewFrameBuffer(bgfx::ViewId(i), surface->target);
        bgfx::setViewRect(bgfx::ViewId(i), 0, 0, uint16_t(canvas.width), uint16_t(canvas.height));
    }

    bgfx::touch(0); // So its cleared even if nothing is drawn
    return true;
}

bool EndBGFX(BGFXSurface* surface, const Canvas& canvas) {
    if (!surface) {
        return false;
    }

    if (!bgfx::isValid(surface->target) || surface->width != canvas.width || surface->height != canvas.height) {
        bgfx::frame(BGFX_FRAME_DISCARD);
        return false;
    }

    const bgfx::Caps* caps = bgfx::getCaps();
    bool isDirect = canvas.stride == canvas.width && !caps->originBottomLeft; // bgfx doesnt write gaps in its rows
    if (!isDirect) {
        surface->pixels.resize(size_t(canvas.width) * canvas.height);
    }

    uint32_t* pixels = isDirect ? canvas.pixels : surface->pixels.data();
    GdiFlush();

    bgfx::blit(bgfx::ViewId(surface->views), { .handle = surface->readable }, { .handle = surface->color });
    uint32_t ready = bgfx::read({ .handle = surface->readable }, pixels);
    uint32_t frame = bgfx::frame(BGFX_FRAME_FLUSH); // Theres no window to show it in

    // Only if something else started bgfx with a render thread
    while ((caps->supported & BGFX_CAPS_RENDERER_MULTITHREADED) && frame < ready) {
        frame = bgfx::frame(BGFX_FRAME_FLUSH);
    }

    for (int y = 0; !isDirect && y < canvas.height; ++y) {
        int from = caps->originBottomLeft ? canvas.height - 1 - y : y;
        std::memcpy(canvas.pixels + size_t(y) * canvas.stride, pixels + size_t(from) * canvas.width, canvas.width * sizeof(uint32_t));
    }

    return true;
}

} // End WPP::GFX Namespace
