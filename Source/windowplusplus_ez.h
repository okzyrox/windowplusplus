#pragma once

#include "windowplusplus.h"

/// "Easy" API for just doing window splitting and such.
namespace wpp::ez {

struct SplitOptions {
    int columns = 2;
    int rows = 2;
    bool splitTitleBar = true; // Otherwise it stays whole across any splits

    /// Slant Cuts

    float columnSlant = 0; // Horizontal 
    float rowSlant = 0; // Vertical (right)
};


/// EZ: Splitting

// Creates a window whose content is split into a grid of parts.
// The paint callback is given the content in one piece, which is then split internally.
HWND CreateBasicSplittableWindow(const Options& options, const SplitOptions& split = {});

// Changes how many parts there are active.
// This will also reset any existing pieces that are split off.
void SetSplitGrid(HWND hwnd, int columns, int rows);

// Sets the gaps between columns and rows in pixels.
// If its too large, then the window will grow either horizontally or vertically (right/down) to fit the gaps better.
void SetSplitGap(HWND hwnd, int x, int y);

// Sets how much the cuts split in slant.
void SetSplitSlant(HWND hwnd, float columnSlant, float rowSlant);


/// EZ: Parts (or Pieces)

// Moves a part away from its place in the grid. The window will grow in any direction to fit it if necessary.
void MovePart(HWND hwnd, int column, int row, int x, int y);

enum class Easing {
    Linear,
    In,
    Out,
    InOut,
    Overshoot,
    Elastic,
    Bounce
};

struct PartAnimation {
    float duration = 0.4f; // Seconds
    Easing easing = Easing::Out;
    POINT target = {}; // Same as MovePart coords
    SIZE targetSize = {}; // Optional: Stretches the part to this size in pixels.
};

// Tween animates a part over time from its current location.
void AnimatePart(HWND hwnd, int column, int row, const PartAnimation& animation);

// If a part is still moving or resizing from an animation.
bool IsPartAnimating(HWND hwnd, int column, int row);

// Returns how far a part has been moved from its place in the grid.
POINT GetPartOffset(HWND hwnd, int column, int row);

// Puts every part back to its original place and size in the grid.
void ResetParts(HWND hwnd);

// Lets the mouse drag the part at a point to a different location
// Call from a mouse button message!
bool DragPart(HWND hwnd, POINT point);

// Finds the part at a point in window coordinates.
bool GetPartAt(HWND hwnd, POINT point, int* column, int* row);

// Get the rectangle of a part in window coordinates.
// Note: These dont include gaps, movement offsets or sizes for pieces!
// Note 2: Parts that are cut with diagonals / slants will return the area around the part as well.
RECT GetPartRect(HWND hwnd, int column, int row);

// Converts a point from window coordinates to "content" coordinates (excluding the titlebar).
bool GetContentPoint(HWND hwnd, POINT* point);

}
