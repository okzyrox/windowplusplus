windowplusplus (window++, or wpp) is a small C++(17) library for creating custom windows with per-pixel transparency & gaps 
whilst looking visually similar to a normal window with the same (ish) features.

* Features
-- Support for transparent cutouts and pixels in individual areas.
-- Emulated Windows titlebar & features
-- User theme support
-- Custom app callbacks.
-- Custom renderer over painting (OpenGL for now! see \Examples\OpenGL)

* Build Requirements
- mingw64
- GDI32 (examples)
- OpenGL (window++opengl & examples)

* TODO
-- More cutout APIs? perhaps for more advanced shapes
-- Animated Images (via CutImage) by default
-- More examples
