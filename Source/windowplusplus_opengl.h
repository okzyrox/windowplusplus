#pragma once

#include "windowplusplus.h"

namespace wpp::gl {

// For displaying OpenGL, I found that making a framebuffer offscreen
// and then copying it manually to the canvas seemed to be most logical and reliable
// also saves on performance and headaches... :)
struct GLSurface;

struct GLOptions {
    // Must be at least 3.0.
    int major = 3;
    int minor = 3;
    bool compatibility = false; // For older API compatibility.
    int samples = 4; // Antialiasing.
};


/// GL: Surfaces

// Creates a surface and its context.
// The context is current by default, so you can load some resources immediately before painting
GLSurface* CreateGLSurface(const GLOptions& options = {});

// Destroys the surface and cleans it up.
void DestroyGLSurface(GLSurface* surface);

// Makes the context current when needing to use OpenGL outside of painting
bool MakeGLCurrent(GLSurface* surface);


/// GL: General

// Starts drawing a frame the size of the canvas.
// This should be called at the start of Painting to the Canvas!
bool BeginGL(GLSurface* surface, const Canvas& canvas);

// Replaces the canvas with the drawn frame. Pixels left with zero alpha are automatically marked
// as cut out for the paint cut out.
bool EndGL(GLSurface* surface, const Canvas& canvas);

// Finds an OpenGL function for the current context.
void* GetGLProc(const char* name);

}
