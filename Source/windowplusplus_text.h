#pragma once

#include "windowplusplus.h"

/// Text drawing utilities, since the base window rendering messes it up a bit..
namespace wpp::text {

enum class Align {
    Left,
    Center,
    Right
};

enum class VerticalAlign {
    Top,
    Center,
    Bottom
};

struct TextStyle {
    const FontFace* font = nullptr;
    int size = 0; // Scaled by DPI.
    int weight = 0; // 0 is auto
    COLORREF color = RGB(255, 255, 255);
    BYTE opacity = 255;

    Align align = Align::Left;
    VerticalAlign verticalAlign = VerticalAlign::Top;
    bool wrap = false; // If not then it is truncated
};

// Draws text inside of an area of the canvas.
// Can go over cut out areas which leaves only the text itself to be visible
void DrawLabel(const Canvas& canvas, const wchar_t* text, const RECT& area, const TextStyle& style = {});

// Get the size that text would take up in pixels.
SIZE MeasureLabel(const Canvas& canvas, const wchar_t* text, const TextStyle& style = {}, int width = 0);

}
