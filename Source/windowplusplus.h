#pragma once

#include <windows.h>
#include <cstdint>

namespace wpp {

// The content drawn to the window.
struct Canvas {
    uint32_t* pixels; // Top-down premultiplied 0xAARRGGBB.
    int width;
    int height;
    int stride; // BitStride in px
    HDC dc;
    UINT dpi;
};

// Must fill the whole canvas
// Pixels with zero alpha are invisible and events pass through below.
using PaintCallback = void (*)(HWND hwnd, const Canvas& canvas, void* user);

// Runs before the wpp handling. Return true to skip that and return *result from the proc.
using MessageCallback = bool (*)(
    HWND hwnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam,
    LRESULT* result,
    void* user
);

enum class TitlePosition {
    Left,
    Center
};

struct Font {
    const wchar_t* file = nullptr; // relative path to a TTF or OTF font.
    const wchar_t* name = nullptr; // An installed font by the name. probably more risky
    int size = 0; // Scaled by DPI.
};

constexpr COLORREF COLOR_AUTO = CLR_INVALID;
struct Palette { // Auto colors are based on the theme, or others that are set.
    COLORREF titleBar = COLOR_AUTO;
    COLORREF inactiveTitleBar = COLOR_AUTO;
    COLORREF text = COLOR_AUTO; // also the button icons
    COLORREF inactiveText = COLOR_AUTO;
    COLORREF border = COLOR_AUTO; // Only goes around the titlebar

    COLORREF buttonHover = COLOR_AUTO;
    COLORREF buttonPressed = COLOR_AUTO;
    COLORREF closeHover = COLOR_AUTO;
    COLORREF closePressed = COLOR_AUTO;
};

constexpr int CENTERED = CW_USEDEFAULT;

struct Options {
    const wchar_t* title = L"";
    TitlePosition titlePosition = TitlePosition::Left;
    Font titleFont; // A custom font for the title text.
    Palette palette; // Overrides the user's theme.
    HICON icon = nullptr;

    int x = CENTERED; // If unset then its centered
    int y = CENTERED; // If unset then its centered

    // Scaled by DPI.
    int width = 600;
    int height = 400;
    int minWidth = 0; // If unset, then uses internal default.
    int minHeight = 0; // If unset, then uses internal default.
    int maxWidth = 0; // If unset, then uses internal default.
    int maxHeight = 0; // If unset, then uses internal default.
    bool resizable = true; 

    bool topmost = false;

    bool minimizeButton = true; // Hidden
    bool maximizeButton = true; // Hidden & disabled

    // Gives each piece its own window when cut from the main window.
    // Mainly an optimisation that allows them to run faster for larger spacings, such as across monitors
    bool pieceWindows = false;

    PaintCallback paint = nullptr; // Runs before Titlebar for the canvas body.
    PaintCallback overlay = nullptr; // Runs after both Painting & internal Titlebar drawing
    MessageCallback message = nullptr;
    void* user = nullptr;
};

/// General:

// Set DPI awareness for the window. Call before creating any windows!
bool EnableDPIAwareness();

// Creates a window with the given options to handle it. Will return `nullptr` on failure.
HWND CreateWPPWindow(const Options& options);

// Request that the window be redrawn, via wpp.
void Redraw(HWND hwnd);

// Changes the titlebar colors.
void SetPalette(HWND hwnd, const Palette& palette);

// Covers the whole monitor without a titlebar, or goes back to how it was. Does nothing while maximized.
// Pieces are joined, but can be set again.
void SetFullscreen(HWND hwnd, bool fullscreen);
bool IsFullscreen(HWND hwnd);

// Get the rectangle of the body (canvas) area in window coordinates.
RECT GetBodyRect(HWND hwnd);

// Get the rectangle of the space for the title in window coordinates
RECT GetTitleRect(HWND hwnd);

// Get the rectangle of all the titlebar buttons in window coordinates.
RECT GetButtonsRect(HWND hwnd);

// Converts DPI pixels to physical pixel values.
int Scale(HWND hwnd, int value);

/// Window Pieces:
constexpr int MAX_CORNERS = 12;

// A command to move or resize an area of the window.
struct Piece {
    RECT source;
    POINT offset;
    SIZE size = {}; // Stretches the area to this size.

    bool attached = false; // (pieceWindows only) If to share a window with the piece before it

    // Optional: A convex shape that only shows what is between these corners.
    // Useful for more dynamic shape cuts or direct paths
    POINT corners[MAX_CORNERS] = {};
    int cornerCount = 0;
};

// Shows only the given pieces of the window. Can be reset with count = 0.
void SetPieces(HWND hwnd, const Piece* pieces, int count);

// If windows is still animating the window, and if so then any things like movements on apps
// should be paused or stopped until its done, otherwise it causes really bad visual bugs!!
bool IsAnimating(HWND hwnd);

// Converts a screen position to relative window coordinates.
POINT GetWindowPoint(HWND hwnd, POINT screen);

struct Image {
    uint32_t* pixels = nullptr; // Same as Canvas.
    int width = 0;
    int height = 0;
};

// A font that is loaded & ready
struct FontFace {
    LOGFONTW font = {};
    int size = 0; // Same as Font.
    wchar_t* file = nullptr;
};

/// Utility:

// Load a natively supported image into memory. (PNG, BMP, GIF, JPEG / anything WIC supports)
bool LoadImageFile(const wchar_t* path, Image* image);

// Free image memory.
void FreeImage(Image* image);

// Loads a font by its file or name.
bool LoadFontFace(const Font& font, FontFace* face);

// Unloads the font and its file.
void FreeFontFace(FontFace* face);

// Set whether the window is opaque or should support transparency on pixels.
void MakeOpaque(const Canvas& canvas);

// Cuts a rectangle from the canvas, making it transparent.
void CutRect(const Canvas& canvas, const RECT& rect);

// Cuts an ellipse from the canvas, making it transparent.
void CutEllipse(const Canvas& canvas, const RECT& bounds);

// Cuts a specific window region from the canvas, making it transparent.
void CutRegion(const Canvas& canvas, HRGN region);

// Places an image over the canvas and cuts out the alpha channel, making it transparent.
void CutImage(const Canvas& canvas, const RECT& dest, const Image& image);

}
