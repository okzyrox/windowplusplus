#pragma once

#include "windowplusplus.h"

/// "Easy" API for just doing window splitting and such.
namespace wpp::ez {

struct SplitOptions {
    int columns = 2;
    int rows = 2;
    bool splitTitleBar = true; // Otherwise it stays whole across any splits
};


/// EZ: Splitting

// Creates a window whose content is split into a grid of parts.
// The paint callback is given the content in one piece, which is then split internally.
HWND CreateBasicSplittableWindow(const Options& options, const SplitOptions& split = {});

// Changes how many parts there are active.
void SetSplitGrid(HWND hwnd, int columns, int rows);

// Sets the gaps between columns and rows in pixels.
// If its too large, then the window will grow either horizontally or vertically (right/down) to fit the gaps better.
void SetSplitGap(HWND hwnd, int x, int y);


/// EZ: Parts

// Get the rectangle of a part in window coordinates.
RECT GetPartRect(HWND hwnd, int column, int row);

// Converts a point from window coordinates to "content" coordinates (which are relative to a part).
bool GetContentPoint(HWND hwnd, POINT* point);

}
