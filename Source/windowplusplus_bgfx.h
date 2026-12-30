#pragma once

#include "windowplusplus.h"
#include <bgfx/bgfx.h>

namespace wpp::gfx {

// Works the same as the OpenGL one
// All the drawing is done offscreen and then it is copied over to the main "canvas" to be painted
// WARNING: bgfx can only be started once per progra.
// WARNING: All graphics calls (and any bgfx calls) need to be on the thread that created the context (surface).
struct BGFXSurface;

struct BGFXOptions {
    // NOTE: OpenGL can cause long start times for shaders & bgfx startup & performs a bit worse than native OpenGL!!
        // However, it does support more modern version of OpenGL unlike the native one.
    // NOTE: D3D12 performs slightly worse for smaller scenes..
    bgfx::RendererType::Enum renderer = bgfx::RendererType::Direct3D11;
    int samples = 4; // Antialiasing. (max : 16)
    int views = 1; // How many views are for drawing. The last view is used for the render copying for painting.
};


/// BGFX: Surfaces

// Creates a surface, and starts bgfx for the first one.
// Resources can be loaded immediately after creation as it is ready
BGFXSurface* CreateBGFXSurface(const BGFXOptions& options = {});

// Destroys the surface.
// NOTE: Resources must be destroyed before calling!
void DestroyBGFXSurface(BGFXSurface* surface);


/// BGFX: General

// Starts drawing a frame the size of the canvas, with its views set up to be drawn to.
// This should be called at the start of Painting to the Canvas!
bool BeginBGFX(BGFXSurface* surface, const Canvas& canvas);

// Submits the frame (dont call bgfx::frame yourself!) and replaces the canvas with it.
// Pixels left with zero alpha are automatically marked as cut out.
bool EndBGFX(BGFXSurface* surface, const Canvas& canvas);

}
