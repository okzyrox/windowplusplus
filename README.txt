windowplusplus (window++, or wpp) is a small C++(17) library for creating custom windows with per-pixel transparency & gaps 
whilst looking visually similar to a normal window with the same (ish) features.

* Features
-- Support for transparent cutouts and pixels in individual areas.
-- Emulated Windows titlebar & features
-- User theme support
-- Custom app callbacks.
-- Custom renderer over painting 
    - Native OpenGL (see \Examples\OpenGLBasic or \Examples\OpenGLSplitting)
    - BGFX Alternating (see \Examples\BGFXBasic)

* Build Requirements
- mingw64
- GDI32 (examples)

* Optional Requirements
- BGFX (window++bgfx & examples)
    - Set "BGFX_DIR" to the root of BGFX.

* TODO
-- Animated Images (via CutImage) by default