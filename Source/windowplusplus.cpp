#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus.h"

#include <windowsx.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <dwrite.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "uxtheme.lib")
#endif

namespace wpp {
namespace {

const wchar_t* CLASS_NAME = L"WPPWindow";
const wchar_t* PIECE_CLASS_NAME = L"WPPPiece";

/// Re-piecing
constexpr LONG STRIP_HEIGHT = 128;
constexpr int BLOCK_WIDTH = 64;
constexpr int COMPARE_DELAY = 30; // Est. Best delay for doing the compare.

/// Scaling
constexpr int BORDER_SIZE = 6;
constexpr int MIN_WIDTH = 200;
constexpr int MIN_HEIGHT = 80;
constexpr int DPI_SCALE = 96;
constexpr int DPI_SCALE_TEN = 960;

/// Colors & Blending
constexpr COLORREF COLOR_WHITE = RGB(255, 255, 255);
constexpr COLORREF COLOR_BLACK = RGB(0, 0, 0);
constexpr COLORREF DEFAULT_CAPTION_COLOR = COLOR_WHITE;
constexpr COLORREF CLOSE_BUTTON_ACTIVE_COLOR = RGB(232, 17, 35);
constexpr uint32_t ACTIVE_FRAME_PIXEL = 0xBF2F2F2F;
constexpr uint32_t INACTIVE_FRAME_PIXEL = 0x842F2F2F;
constexpr uint32_t INNER_FRAME_PIXEL = 0x08080808;

constexpr int INACTIVE_FOREGROUND_BLEND = 40;
constexpr int BUTTON_HOVER_BLEND = 10;
constexpr int BUTTON_PRESSED_BLEND = 20;
constexpr int CLOSE_BUTTON_PRESSED_BLEND = 60;
constexpr int ACCENT_FRAME_BLEND = 8;

constexpr DWORD FADE_MS = 180;

// Unlikely to clash hopefully.
constexpr UINT_PTR FADE_TIMER = 0x53504C54;
constexpr UINT_PTR ANIMATION_TIMER = 0x53504C55;

// A bit longer than the window animations, which windows never tells us the end of....
constexpr UINT ANIMATION_MS = 300;

struct CaptionPalette {
    COLORREF background;
    COLORREF foreground;
    COLORREF inactiveForeground;
};

struct CaptionButtonPalette {
    COLORREF restGlyph;
    COLORREF mainGlyph;
    COLORREF mainBackground;
};

enum CaptionButton {
    BUTTON_NONE = -1,
    BUTTON_MINIMIZE,
    BUTTON_MAXIMIZE,
    BUTTON_CLOSE,
    BUTTON_COUNT
};

struct TitleBarTheme {
    bool accent;
    COLORREF active;
    COLORREF inactive;
};

struct FramePalette {
    uint32_t outer;
    uint32_t inner;
};

struct CanvasBuffer {
    HBITMAP bitmap;
    uint32_t* pixels; 
    int width; // Might be larger than the canvas contents sometimes..
    int height;
};

struct PieceWindow {
    HWND hwnd;
    RECT source; // Of its first piece so that it can be kept in the same window
    POINT corners[MAX_CORNERS];
    RECT area; // Relative to the whole window
    uint64_t picture; // Which pieces it's showing.
};

struct RowChange { // Which part of a row is different
    LONG left;
    LONG right;
};

struct State {
    HWND hwnd;
    PaintCallback paint;
    PaintCallback overlay;
    MessageCallback message;
    void* user;

    HBITMAP bitmap;
    uint32_t* pixels;
    int width;
    int height;
    bool isRendering;

    // Pieces
    Piece* pieces;
    int pieceCount;
    Piece* awaitedPieces;
    int awaitedCount;
    bool isAwaitingPieces;
    RECT view; // The actual window, relative to the top left of the whole one
    SIZE normalSize; // Before being maximized
    RECT normalView;
    CanvasBuffer output;
    bool isPresenting;
    bool isDragging;
    bool isMaximized; // Unlike IsZoomed, this only changes once windows is finished with it
    bool isMinimized;
    bool isRescaling;
    bool isAnimating; // Opening, maximizing or restoring
    bool isShown;

    // Piece Windows
    bool usePieceWindows;
    bool isSeparated; // The main window is invisible, and the pieces are in their own
    PieceWindow* pieceWindows; // Lowest to highest, followed by any hidden ones
    int pieceWindowCount;
    int shownPieceWindows;
    SIZE blankSize; // Of the main window when it was made invisible
    HWND mouseWindow; // Which one the mouse was last over
    uint64_t* shownBlocks; // Hashes of what the piece windows were last drawn from
    RowChange* rowChanges;
    SIZE shownSize;
    int compareDelay;

    // Fullscreen
    bool isFullscreen;
    RECT windowedRect; // To go back to
    LONG_PTR windowedStyle;

    UINT dpi;
    int titleBarHeight;
    TitleBarTheme theme;
    Palette palette;
    HFONT captionFont;
    HFONT glyphFont;
    HICON captionIcon;
    HICON iconSource; // Not owned.

    // Customisation
    TitlePosition titlePosition;
    FontFace titleFont;

    // Size limits
    SIZE minSize;
    SIZE maxSize;
    bool isResizable;

    // Buttons
    bool isWindowActive;
    bool isTrackingMouse;
    int recentButton;
    int pressedButton;
    DWORD fadeStart[BUTTON_COUNT];
    bool fading[BUTTON_COUNT];
};

/// Utils

int Scale(const State* s, int value) {
    return MulDiv(value, s->dpi, DPI_SCALE);
}

// Scales a length of a scaled DPI pixel.
int Scale10(const State* s, int tenths) {
    return MulDiv(tenths, s->dpi, DPI_SCALE_TEN);
}

int FrameThickness(const State* s) {
    return std::max(1, int(s->dpi / DPI_SCALE));
}

COLORREF Blend(COLORREF under, COLORREF over, int percent) {
    auto mix = [percent](int a, int b) {
        return (a * (100 - percent) + b * percent + 50) / 100;
    };

    return RGB(
        mix(GetRValue(under), GetRValue(over)),
        mix(GetGValue(under), GetGValue(over)),
        mix(GetBValue(under), GetBValue(over))
    );
}

bool IsDark(COLORREF c) {
    return GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114 < 128 * 1000;
}

COLORREF ColorOr(COLORREF color, COLORREF fallback) {
    return color == COLOR_AUTO ? fallback : color;
}

COLORREF ContrastColor(COLORREF background) {
    return IsDark(background) ? COLOR_WHITE : COLOR_BLACK;
}

CaptionPalette GetCaptionPalette(const State* s) {
    const Palette& custom = s->palette;

    COLORREF background = s->isWindowActive ? ColorOr(custom.titleBar, s->theme.active) : ColorOr(custom.inactiveTitleBar, ColorOr(custom.titleBar, s->theme.inactive));
    COLORREF foreground = ColorOr(custom.text, ContrastColor(background));

    return {
        background,
        foreground,
        ColorOr(custom.inactiveText, Blend(background, foreground, INACTIVE_FOREGROUND_BLEND))
    };
}

CaptionButtonPalette GetCaptionButtonPalette(const State* s, int button, bool pressed, const CaptionPalette& caption) {
    const Palette& custom = s->palette;
    COLORREF mainBackground;
    COLORREF mainGlyph;

    if (button == BUTTON_CLOSE) {
        COLORREF hover = ColorOr(custom.closeHover, CLOSE_BUTTON_ACTIVE_COLOR);
        mainBackground = pressed ? ColorOr(custom.closePressed, Blend(caption.background, hover, CLOSE_BUTTON_PRESSED_BLEND)) : hover;
        mainGlyph = ContrastColor(hover);
    } else {
        COLORREF hover = ColorOr(custom.buttonHover, Blend(caption.background, caption.foreground, BUTTON_HOVER_BLEND));
        COLORREF press = custom.buttonHover == COLOR_AUTO ? Blend(caption.background, caption.foreground, BUTTON_PRESSED_BLEND) : Blend(hover, caption.foreground, BUTTON_HOVER_BLEND);
        mainBackground = pressed ? ColorOr(custom.buttonPressed, press) : hover;
        mainGlyph = caption.foreground;
    }

    return {
        s->isWindowActive ? caption.foreground : caption.inactiveForeground,
        mainGlyph,
        mainBackground
    };
}

uint32_t OpaquePixel(COLORREF color) {
    return 0xFF000000 | (uint32_t(GetRValue(color)) << 16) | (uint32_t(GetGValue(color)) << 8) | uint32_t(GetBValue(color));
}

FramePalette GetFramePalette(const State* s) {
    const Palette& custom = s->palette;
    bool colored = s->isWindowActive && (s->theme.accent || custom.titleBar != COLOR_AUTO);

    if (colored || custom.border != COLOR_AUTO) {
        COLORREF titleBar = ColorOr(custom.titleBar, s->theme.active);
        COLORREF accent = ColorOr(custom.border, Blend(titleBar, DEFAULT_CAPTION_COLOR, ACCENT_FRAME_BLEND));
        uint32_t pixel = OpaquePixel(accent);
        return { 
            pixel, 
            pixel 
        };
    }

    uint32_t pix = s->isWindowActive ? ACTIVE_FRAME_PIXEL : INACTIVE_FRAME_PIXEL;
    return {
        pix,
        INNER_FRAME_PIXEL
    };
}

void FillPixels(State* s, int x, int y, int w, int h, uint32_t colour) {
    int right = std::min(x + w, s->width);
    int bottom = std::min(y + h, s->height);

    for (int py = std::max(y, 0); py < bottom; ++py) {
        for (int px = std::max(x, 0); px < right; ++px) {
            s->pixels[py * s->width + px] = colour;
        }
    }
}

/// Windows Utils

bool ReadDwmSetting(const wchar_t* name, DWORD& value) {
    DWORD size = sizeof(value);

    return RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\DWM",
        name,
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    ) == ERROR_SUCCESS;
}

void LoadTheme(State* s) {
    s->theme = { false, DEFAULT_CAPTION_COLOR, DEFAULT_CAPTION_COLOR };

    DWORD enabled = 0;
    DWORD colour = 0;

    // User Window Title/Border themes..
    if (ReadDwmSetting(L"ColorPrevalence", enabled) && enabled && ReadDwmSetting(L"AccentColor", colour)) {
        s->theme.accent = true;
        s->theme.active = static_cast<COLORREF>(colour & 0xFFFFFF); // 0xAABBGGRR
        s->theme.inactive = s->theme.active;

        if (ReadDwmSetting(L"AccentColorInactive", colour)) {
            s->theme.inactive = static_cast<COLORREF>(colour & 0xFFFFFF);
        }
    }
}

void UpdateMetrics(State* s) {
    if (s->isFullscreen) {
        s->titleBarHeight = 0;
        return;
    }

    s->titleBarHeight = GetSystemMetricsForDpi(SM_CYCAPTION, s->dpi);

    if (!IsZoomed(s->hwnd)) { // If offscreen, then push offscreen
        s->titleBarHeight += GetSystemMetricsForDpi(SM_CYSIZEFRAME, s->dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, s->dpi);
    }
}

int GlyphSize(const State* s) {
    // If only the glyphs were scaled and not fixed...
    if (s->dpi >= 288) {
        return 30; 
    }
    if (s->dpi >= 192) {
        return 20; 
    }
    if (s->dpi >= 144) {
        return 15; 
    }
    if (s->dpi >= 120) {
        return 12; 
    }
    return 10;
}

bool FetchFontFile(const wchar_t* path, const wchar_t* name, LOGFONTW* font) {
    // Loading this here so I dont have to deal with more things to link (lazy)
    HMODULE library = LoadLibraryExW(L"dwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create = library ? reinterpret_cast<decltype(&DWriteCreateFactory)>(
        reinterpret_cast<void*>(GetProcAddress(library, "DWriteCreateFactory"))
    ) : nullptr;

    IDWriteFactory* factory = nullptr;
    IDWriteGdiInterop* interop = nullptr;
    IDWriteFontFile* file = nullptr;
    BOOL supported = FALSE;
    DWRITE_FONT_FILE_TYPE fileType = DWRITE_FONT_FILE_TYPE_UNKNOWN;
    DWRITE_FONT_FACE_TYPE faceType = DWRITE_FONT_FACE_TYPE_UNKNOWN;
    UINT32 count = 0;
    bool found = false;

    bool ok =
        create &&
        SUCCEEDED(create(
            DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&factory)
        )) &&
        SUCCEEDED(factory->GetGdiInterop(&interop)) && // "LOGFONT?"
        SUCCEEDED(factory->CreateFontFileReference(path, nullptr, &file)) && // "Is a font file?"
        SUCCEEDED(file->Analyze(&supported, &fileType, &faceType, &count)) && // "Supported font file"
        supported;

    for (UINT32 i = 0; ok && !found && i < count; ++i) {
        IDWriteFontFace* face = nullptr;
        if (FAILED(factory->CreateFontFace(faceType, 1, &file, i, DWRITE_FONT_SIMULATIONS_NONE, &face))) {
            continue;
        }

        // Quite messy.. maybe could use like stb?
        found = SUCCEEDED(interop->ConvertFontFaceToLOGFONT(face, font)) && (!name || lstrcmpiW(name, font->lfFaceName) == 0);
        face->Release();
    }

    if (file) {
        file->Release();
    }

    if (interop) {
        interop->Release();
    }

    if (factory) {
        factory->Release();
    }

    return found;
}

int CALLBACK OnFontFound(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) {
    *reinterpret_cast<bool*>(found) = true;
    return 0;
}

bool FontExists(const LOGFONTW& font) {
    LOGFONTW search = {};
    search.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(search.lfFaceName, font.lfFaceName, LF_FACESIZE);

    bool found = false;
    HDC dc = CreateCompatibleDC(nullptr);
    // Random from available (hack)
    // better than nothing
    EnumFontFamiliesExW(dc, &search, OnFontFound, reinterpret_cast<LPARAM>(&found), 0);
    DeleteDC(dc);

    return found;
}

wchar_t* FullPath(const wchar_t* path) {
    DWORD size = GetFullPathNameW(path, 0, nullptr, nullptr);
    auto* full = static_cast<wchar_t*>(size ? std::malloc(size * sizeof(wchar_t)) : nullptr);

    if (full) {
        GetFullPathNameW(path, size, full, nullptr);
    }

    return full;
}

HFONT CreateTitleFont(const State* s, LOGFONTW font) {
    const LOGFONTW& custom = s->titleFont.font;
    if (custom.lfFaceName[0]) {
        font.lfWeight = custom.lfWeight;
        font.lfItalic = custom.lfItalic;
        font.lfCharSet = DEFAULT_CHARSET;
        lstrcpynW(font.lfFaceName, custom.lfFaceName, LF_FACESIZE);
    } else if (s->titleFont.size <= 0) {
        return CreateFontIndirectW(&font);
    }

    if (s->titleFont.size > 0) {
        font.lfHeight = -Scale(s, s->titleFont.size);
    }

    HFONT created = CreateFontIndirectW(&font);
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, created);
    TEXTMETRICW metrics = {};

    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, old);
    DeleteDC(dc);
    int space = GetSystemMetricsForDpi(SM_CYCAPTION, s->dpi);

    if (metrics.tmHeight > space) {
        DeleteObject(created);
        // Cut off if taller
        font.lfHeight = -std::max(1, MulDiv(metrics.tmHeight - metrics.tmInternalLeading, space, metrics.tmHeight));
        created = CreateFontIndirectW(&font);
    }

    return created;
}

void FreeTitleBarResources(State* s) {
    if (s->captionFont) {
        DeleteObject(s->captionFont);
    }

    if (s->glyphFont) {
        DeleteObject(s->glyphFont);
    }

    if (s->captionIcon) {
        DestroyIcon(s->captionIcon);
    }

    s->captionFont = nullptr;
    s->glyphFont = nullptr;
    s->captionIcon = nullptr;
}

void LoadTitleBarResources(State* s) {
    FreeTitleBarResources(s);

    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoForDpi(
        SPI_GETNONCLIENTMETRICS,
        sizeof(metrics),
        &metrics,
        0,
        s->dpi
    );

    s->captionFont = CreateTitleFont(s, metrics.lfCaptionFont);
    s->glyphFont = CreateFontW(
        -GlyphSize(s), 0, 0, 0,
        FW_NORMAL,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        L"Segoe MDL2 Assets"
    );

    int iconSize = GetSystemMetricsForDpi(SM_CXSMICON, s->dpi);
    s->captionIcon = static_cast<HICON>(CopyImage(
        s->iconSource ? s->iconSource : LoadIconW(nullptr, reinterpret_cast<LPCWSTR>(IDI_APPLICATION)),
        IMAGE_ICON,
        iconSize, iconSize,
        0
    )); // A native copy seems to have proper image filtering for alpha unlike DrawIconEx
    // So ill just use it for now until i find a better solution
}

int IconLeft(const State* s) {
    if (IsZoomed(s->hwnd)) {
        return FrameThickness(s);
    }

    return FrameThickness(s) + GetSystemMetricsForDpi(SM_CXSIZEFRAME, s->dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, s->dpi);
}

bool HasButton(const State* s, int button) {
    LONG_PTR style = GetWindowLongPtrW(s->hwnd, GWL_STYLE);

    switch (button) {
        case BUTTON_MINIMIZE:
            return style & WS_MINIMIZEBOX;
        case BUTTON_MAXIMIZE:
            return style & WS_MAXIMIZEBOX;
        default:
            return true;
    }
}

int ButtonSlot(const State* s, int button) {
    int slot = button;
    for (int i = button + 1; i < BUTTON_COUNT; ++i) {
        slot += !HasButton(s, i); // Fill
    }

    return slot;
}

RECT ButtonRect(const State* s, int button) {
    // todo: make more dynamic from resolution maybe??
    static const int left[BUTTON_COUNT] = { 1404, 936, 472 };
    static const int right[BUTTON_COUNT] = { 940, 476, 8 };

    bool zoomed = IsZoomed(s->hwnd);
    int frame = FrameThickness(s);
    int slot = ButtonSlot(s, button);

    return {
        s->width - Scale10(s, left[slot]),
        zoomed ? 0 : std::max(1, frame / 2),
        s->width - Scale10(s, right[slot]),
        s->titleBarHeight - (zoomed ? frame : frame / 2)
    };
}

int ButtonAt(const State* s, int x, int y) {
    if (y < 0 || y >= s->titleBarHeight || x >= s->width) {
        return BUTTON_NONE;
    }

    for (int i = BUTTON_COUNT - 1; i >= 0; --i) {
        if (HasButton(s, i) && x >= ButtonRect(s, i).left) {
            return i;
        }
    }

    return BUTTON_NONE;
}

// Where the leftmost button starts.
int ButtonsLeft(const State* s) {
    int first = BUTTON_MINIMIZE;
    while (!HasButton(s, first)) {
        ++first;
    }

    return ButtonRect(s, first).left;
}

// Everything between the icon and the buttons.
RECT TitleRect(const State* s) {
    return {
        IconLeft(s) + GetSystemMetricsForDpi(SM_CXSMICON, s->dpi) + Scale10(s, 20),
        0,
        ButtonsLeft(s),
        s->titleBarHeight
    };
}

/// Window Drawing

void DrawMinimizeGlyph(const State* s, HDC dc, int x, int y, COLORREF colour) {
    int size = GlyphSize(s);
    int thickness = size / 10;
    int top = y + (size - thickness) / 2; // guestimate

    RECT line = { 
        x,
        top,
        x + size,
        top + thickness
    };

    SetDCBrushColor(dc, colour);
    FillRect(dc, &line, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void DrawCloseGlyph20(HDC dc, int x, int y, COLORREF colour) {
    constexpr int SIZE = 20;
    static const int opacity[] = { 96, 78, 6 }; // from diagonal

    for (int py = 0; py < SIZE; ++py) {
        for (int px = 0; px < SIZE; ++px) {
            int a = std::abs(px - py);
            int b = std::abs(px + py - (SIZE - 1));
            int distance = std::min(a, b);
            if (distance > 2) {
                continue;
            }

            int percent = opacity[distance];
            int edgeX = std::min(px, SIZE - 1 - px);
            int edgeY = std::min(py, SIZE - 1 - py);

            if (edgeX + edgeY == 0) {
                percent = 18;
            } else if (edgeX + edgeY == 1) {
                percent = 72;
            }

            SetPixelV(
                dc, x + px, y + py,
                Blend(GetPixel(dc, x + px, y + py), colour, percent)
            );
        }
    }
}

void DrawCaptionButton(State* s, HDC dc, int button, const CaptionPalette& caption) {
    static const int glyphLeft[BUTTON_COUNT] = { 1212, 752, 284 };

    RECT rect = ButtonRect(s, button);
    bool hot = s->recentButton == button && (s->pressedButton == BUTTON_NONE || s->pressedButton == button);
    bool pressed = hot && s->pressedButton == button;

    CaptionButtonPalette palette = GetCaptionButtonPalette(s, button, pressed, caption);

    int strength = hot ? 100 : 0;
    if (!hot && s->fading[button]) {
        DWORD elapsed = GetTickCount() - s->fadeStart[button];
        if (elapsed < FADE_MS) {
            strength = 100 - int(elapsed * 100 / FADE_MS);

        } else {
            s->fading[button] = false;
        }
    }

    if (strength > 0) {
        SetDCBrushColor(dc, Blend(caption.background, palette.mainBackground, strength));
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    COLORREF colour = Blend(palette.restGlyph, palette.mainGlyph, strength);
    int x = s->width - Scale10(s, glyphLeft[ButtonSlot(s, button)]);
    int y = rect.top + (rect.bottom - rect.top - GlyphSize(s)) / 2;

    if (button == BUTTON_MINIMIZE) {
        DrawMinimizeGlyph(s, dc, x, y, colour);
        return;
    }

    if (button == BUTTON_CLOSE && GlyphSize(s) == 20) {
        DrawCloseGlyph20(dc, x, y, colour);
        return;
    }

    wchar_t glyph = L'\xE8BB'; // Minimize
    if (button == BUTTON_MAXIMIZE) {
        glyph = IsZoomed(s->hwnd) ? L'\xE923' : L'\xE922';
    } // Maximize/Restore

    SelectObject(dc, s->glyphFont);
    SetTextColor(dc, colour);
    TextOutW(dc, x, y, &glyph, 1);
}

void DrawTitleBar(State* s, HDC dc) {
    RECT title = { 0, 0, s->width, s->titleBarHeight };
    CaptionPalette caption = GetCaptionPalette(s);
    HGDIOBJ oldFont = GetCurrentObject(dc, OBJ_FONT);

    SetDCBrushColor(dc, caption.background);
    FillRect(dc, &title, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetBkMode(dc, TRANSPARENT);

    int iconSize = GetSystemMetricsForDpi(SM_CXSMICON, s->dpi);
    int captionHeight = GetSystemMetricsForDpi(SM_CYCAPTION, s->dpi);
    int x = IconLeft(s);

    // Window Icon
    int contentTop = (s->titleBarHeight - captionHeight) / 2;
    DrawIconEx(
        dc,
        x,
        contentTop + (captionHeight - iconSize) / 2,
        s->captionIcon,
        iconSize, iconSize,
        0, nullptr, DI_NORMAL
    );
    // Window Title
    wchar_t text[256] = L"";
    GetWindowTextW(s->hwnd, text, 256);

    RECT textRect = TitleRect(s);
    textRect.top = contentTop;
    textRect.right -= Scale(s, 4);
    textRect.bottom = contentTop + captionHeight;

    SelectObject(dc, s->captionFont);

    if (s->titlePosition == TitlePosition::Center) {
        RECT size = {};
        DrawTextW(dc, text, -1, &size, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);

        // Smaller windows that cant fit it wont use centered
        // cause thats dumb
        LONG centered = std::min((s->width - size.right) / 2, textRect.right - size.right);
        textRect.left = std::max(textRect.left, centered);
    }

    SetTextColor(dc, s->isWindowActive ? caption.foreground : caption.inactiveForeground);

    DrawTextW(
        dc,
        text,
        -1,
        &textRect,
        DT_SINGLELINE |
        DT_VCENTER |
        DT_LEFT |
        DT_NOPREFIX |
        DT_END_ELLIPSIS
    );

    // Buttons!!
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        if (HasButton(s, i)) {
            DrawCaptionButton(s, dc, i, caption);
        }
    }

    SelectObject(dc, oldFont);
}

void DrawTitleBarFrame(State* s) {
    int frame = FrameThickness(s);
    FramePalette palette = GetFramePalette(s);

    for (int i = frame - 1; i >= 0; --i) {
        uint32_t colour = i == 0 ? palette.outer : palette.inner;
        RECT hot = {};

        if (i > 0 && s->recentButton != BUTTON_NONE) {
            hot = ButtonRect(s, s->recentButton);
        }

        if (i >= hot.top && hot.right > hot.left) {   
            // Show through on edges if highlighted
            FillPixels(s, 0, i, hot.left, 1, colour);
            FillPixels(s, hot.right, i, s->width - hot.right, 1, colour);
        } else {
            FillPixels(s, 0, i, s->width, 1, colour);
        }

        FillPixels(s, i, i, 1, s->titleBarHeight - i, colour);
        FillPixels(s, s->width - 1 - i, i, 1, s->titleBarHeight - i, colour);
    }
}

HBITMAP CreatePixels(int w, int h, uint32_t** pixels) {
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(
        nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0
    );
    *pixels = static_cast<uint32_t*>(bits);

    return bitmap;
}

void CreateBuffer(State* s, int w, int h) {
    if (s->bitmap) {
        DeleteObject(s->bitmap);
    }

    s->width = w;
    s->height = h;
    s->bitmap = CreatePixels(w, h, &s->pixels);
}

void FreeCanvasBuffer(CanvasBuffer* buffer) {
    if (buffer->bitmap) {
        DeleteObject(buffer->bitmap);
    }

    *buffer = {};
}

bool PrepareCanvasBuffer(CanvasBuffer* buffer, int w, int h, const RECT& clear) {
    if (w > buffer->width || h > buffer->height) {
        int width = (std::max(w, buffer->width) + 255) & ~255;
        int height = (std::max(h, buffer->height) + 255) & ~255;

        FreeCanvasBuffer(buffer);
        buffer->bitmap = CreatePixels(width, height, &buffer->pixels);

        if (!buffer->bitmap) {
            return false;
        }

        buffer->width = width;
        buffer->height = height;
    }

    for (LONG y = clear.top; y < clear.bottom; ++y) {
        std::fill_n(buffer->pixels + y * buffer->width + clear.left, clear.right - clear.left, 0u);
    }

    return true;
}

int BodyHeight(const State* s) {
    return std::max(0, s->height - s->titleBarHeight);
}

void DrawBody(State* s, HDC dc) {
    int bodyHeight = BodyHeight(s);
    if (bodyHeight == 0) {
        return;
    }

    if (!s->paint) {
        FillPixels(
            s, 0, s->titleBarHeight, s->width, bodyHeight, 0xFFFFFFFF
        );

        return;
    }

    Canvas canvas = {
        s->pixels + s->titleBarHeight * s->width,
        s->width,
        bodyHeight,
        s->width,
        dc,
        s->dpi
    };

    int saved = SaveDC(dc);
    SetViewportOrgEx(dc, 0, s->titleBarHeight, nullptr);
    IntersectClipRect(dc, 0, 0, s->width, bodyHeight);

    s->paint(s->hwnd, canvas, s->user);
    RestoreDC(dc, saved);
    GdiFlush();
}

void DrawOverlay(State* s, HDC dc) {
    if (!s->overlay) {
        return;
    }

    Canvas canvas = {
        s->pixels,
        s->width,
        s->height,
        s->width,
        dc,
        s->dpi
    };

    int saved = SaveDC(dc);
    s->overlay(s->hwnd, canvas, s->user);
    RestoreDC(dc, saved);
    GdiFlush();
}

/// Pieces

int Width(const RECT& r) {
    return r.right - r.left;
}

int Height(const RECT& r) {
    return r.bottom - r.top;
}

RECT WholeRect(const State* s) {
    return { 0, 0, s->width, s->height };
}

bool HasPieces(const State* s) {
    return !s->isMaximized && s->pieceCount > 0;
}

// Need to wait for animations to finish otherwise the pieces will get swapped mid animation
// Windows I love you and I hate you.
bool CanChangePieces(const State* s) {
    return !s->isAnimating && !s->isMaximized && !s->isMinimized;
}

void ApplyPieces(State* s) {
    if (s->isAwaitingPieces) {
        std::swap(s->pieces, s->awaitedPieces);
        s->pieceCount = s->awaitedCount;
        s->isAwaitingPieces = false;
    }
}

void StartAnimation(State* s) {
    s->isAnimating = true;
    SetTimer(s->hwnd, ANIMATION_TIMER, ANIMATION_MS, nullptr);
}

void EndAnimation(State* s) {
    s->isAnimating = false;
    KillTimer(s->hwnd, ANIMATION_TIMER);

    if (CanChangePieces(s)) {
        ApplyPieces(s);
    }
}

RECT MovedRect(const Piece& piece) {
    RECT r = piece.source;
    r.right = r.left + (piece.size.cx > 0 ? piece.size.cx : Width(r));
    r.bottom = r.top + (piece.size.cy > 0 ? piece.size.cy : Height(r));
    OffsetRect(&r, piece.offset.x, piece.offset.y);
    return r;
}

bool IsStretched(const Piece& piece) {
    RECT r = MovedRect(piece);
    return Width(r) != Width(piece.source) || Height(r) != Height(piece.source);
}

/// Piece Shapes

struct ShapeEdge { // How far inner a point is
    double x;
    double y;
    double offset;
};

struct Shape {
    ShapeEdge edges[MAX_CORNERS];
    int count; // 0 if its just a rectangle
};

struct ShapeRow {
    LONG left;
    LONG right;
    // Edges
    LONG solidLeft;
    LONG solidRight;
};

Shape GetShape(const Piece& piece) { // Handles for corner based shapes for more dynamic shapes support
    Shape shape = {};
    int count = std::min(piece.cornerCount, MAX_CORNERS);
    if (count < 3) {
        return shape;
    }

    double x[MAX_CORNERS];
    double y[MAX_CORNERS];
    double area = 0;
    RECT to = MovedRect(piece);
    double scaleX = double(Width(to)) / std::max(1, Width(piece.source));
    double scaleY = double(Height(to)) / std::max(1, Height(piece.source));

    for (int i = 0; i < count; ++i) {
        x[i] = to.left + (piece.corners[i].x - piece.source.left) * scaleX;
        y[i] = to.top + (piece.corners[i].y - piece.source.top) * scaleY;
    }
    for (int i = 0; i < count; ++i) {
        int next = (i + 1) % count;
        area += x[i] * y[next] - x[next] * y[i];
    }

    double side = area < 0 ? -1 : 1; // Corner Dir
    for (int i = 0; i < count; ++i) {
        int next = (i + 1) % count;
        double dx = x[next] - x[i];
        double dy = y[next] - y[i];
        double length = std::sqrt(dx * dx + dy * dy);

        if (length > 0) {
            ShapeEdge& edge = shape.edges[shape.count++];
            edge.x = -dy * side / length;
            edge.y = dx * side / length;
            edge.offset = -(edge.x * x[i] + edge.y * y[i]);
        }
    }

    return shape;
}

double GetCoverage(const Shape& shape, LONG x, LONG y) {
    double coverage = 1;
    for (int i = 0; i < shape.count; ++i) {
        const ShapeEdge& edge = shape.edges[i];
        // Fading so we dont get a line between the two
        // for sum smooth borders 
        coverage = std::min(coverage, edge.x * (x + 0.5) + edge.y * (y + 0.5) + edge.offset + 1);
    }

    return coverage;
}

ShapeRow GetShapeRow(const Shape& shape, LONG y, LONG left, LONG right) {
    ShapeRow row = { left, right, left, right };
    auto limit = [&](double x) {
        return LONG(std::max(double(left), std::min(x, double(right))));
    };

    for (int i = 0; i < shape.count; ++i) {
        const ShapeEdge& edge = shape.edges[i];
        double start = edge.x * 0.5 + edge.y * (y + 0.5) + edge.offset;

        if (std::fabs(edge.x) < 1e-9) {
            if (start <= -1) {
                row.right = row.left;
            }
            if (start < 0) {
                row.solidRight = row.solidLeft;
            }
        } else if (edge.x > 0) {
            row.left = std::max(row.left, limit(std::floor((-1 - start) / edge.x) + 1));
            row.solidLeft = std::max(row.solidLeft, limit(std::ceil(-start / edge.x)));
        } else {
            row.right = std::min(row.right, limit(std::ceil((-1 - start) / edge.x)));
            row.solidRight = std::min(row.solidRight, limit(std::floor(-start / edge.x) + 1));
        }
    }

    return row;
}

RECT PieceView(const State* s) {
    if (!HasPieces(s)) {
        return WholeRect(s);
    }

    RECT view = {};
    for (int i = 0; i < s->pieceCount; ++i) {
        RECT r = MovedRect(s->pieces[i]);
        UnionRect(&view, &view, &r);
    }

    return IsRectEmpty(&view) ? WholeRect(s) : view;
}

uint32_t BlendPixel(uint32_t under, uint32_t over) {
    uint32_t alpha = over >> 24;
    if (alpha == 255 || under == 0) {
        return over;
    }

    uint32_t keep = 256 - alpha - (alpha >> 7);
    return over + (((under & 0xFF00FF) * keep >> 8) & 0xFF00FF) + ((under >> 8 & 0xFF00FF) * keep & 0xFF00FF00);
}

uint32_t MixPixels(uint32_t a, uint32_t b, uint32_t mix) {
    uint32_t low = ((a & 0xFF00FF) * (256 - mix) + (b & 0xFF00FF) * mix) >> 8 & 0xFF00FF;
    uint32_t high = ((a >> 8 & 0xFF00FF) * (256 - mix) + (b >> 8 & 0xFF00FF) * mix) & 0xFF00FF00;
    return low | high;
}

uint32_t SoftenPixel(uint32_t pixel, const Shape& shape, const ShapeRow& row, LONG x, LONG y) {
    if (x >= row.solidLeft && x < row.solidRight) {
        return pixel;
    }

    double coverage = std::max(0.0, std::min(GetCoverage(shape, x, y), 1.0));
    return MixPixels(0, pixel, uint32_t(coverage * 256));
}

void DrawStretchedPiece(State* s, const Piece& piece, const RECT& view, const RECT& clip) {
    RECT whole = WholeRect(s);
    RECT to = MovedRect(piece);
    RECT from, r;
    if (!IntersectRect(&from, &piece.source, &whole) || !IntersectRect(&r, &to, &clip)) {
        return;
    }

    Shape shape = GetShape(piece);
    int64_t stepX = (int64_t(Width(piece.source)) << 16) / Width(to);
    int64_t stepY = (int64_t(Height(piece.source)) << 16) / Height(to);
    auto clamp = [](int64_t position, LONG low, LONG high) {
        return std::max(int64_t(low) << 16, std::min(position, int64_t(high - 1) << 16));
    };

    for (LONG y = r.top; y < r.bottom; ++y) {
        int64_t v = (int64_t(piece.source.top) << 16) + ((2 * int64_t(y - to.top) + 1) * stepY - 65536) / 2;
        v = clamp(v, from.top, from.bottom);

        LONG row = LONG(v >> 16);
        const uint32_t* upper = s->pixels + row * s->width;
        const uint32_t* lower = s->pixels + std::min(row + 1, from.bottom - 1) * s->width;

        uint32_t* out = s->output.pixels + (y - view.top) * s->output.width - view.left;
        uint32_t mixedY = uint32_t(v >> 8 & 255);
        ShapeRow visible = GetShapeRow(shape, y, r.left, r.right);
        LONG last = -1;
        uint32_t left = 0;
        uint32_t right = 0;
        // todo: maybe an option for not scaling the titlebar / buttons?
        // or no blend idk
        int64_t u = (int64_t(piece.source.left) << 16) + ((2 * int64_t(r.left - to.left) + 1) * stepX - 65536) / 2;
        for (LONG x = r.left; x < visible.right; ++x, u += stepX) {
            if (x < visible.left) {
                continue;
            }

            LONG column = LONG(u >> 16);
            uint32_t mixX = uint32_t(u) >> 8 & 255;

            if (column < from.left) {
                column = from.left;
                mixX = 0;
            } else if (column >= from.right - 1) {
                column = from.right - 1;
                mixX = 0;
            }

            if (column != last) {
                LONG next = std::min(column + 1, from.right - 1);
                left = column == last + 1 && last >= 0 ? right : MixPixels(upper[column], lower[column], mixedY);
                right = MixPixels(upper[next], lower[next], mixedY);
                last = column;
            }

            out[x] = BlendPixel(out[x], SoftenPixel(MixPixels(left, right, mixX), shape, visible, x, y));
        }
    }
}

bool DrawPieces(State* s, const Piece* pieces, int count, const RECT& view, const RECT& clip) {
    RECT clear = clip; // maybe can be integrated with renderers? for now its fine
    OffsetRect(&clear, -view.left, -view.top);
    if (!PrepareCanvasBuffer(&s->output, Width(view), Height(view), clear)) {
        return false;
    }

    for (int i = 0; i < count; ++i) {
        if (IsStretched(pieces[i])) {
            DrawStretchedPiece(s, pieces[i], view, clip);
            continue;
        }

        POINT offset = pieces[i].offset;
        Shape shape = GetShape(pieces[i]);

        RECT r = {
            std::max({ pieces[i].source.left, 0L, clip.left - offset.x }),
            std::max({ pieces[i].source.top, 0L, clip.top - offset.y }),
            std::min({ pieces[i].source.right, LONG(s->width), clip.right - offset.x }),
            std::min({ pieces[i].source.bottom, LONG(s->height), clip.bottom - offset.y })
        };
        
        // Devious
        for (LONG y = r.top; y < r.bottom; ++y) {
            const uint32_t* from = s->pixels + y * s->width;
            uint32_t* to = s->output.pixels + (y + offset.y - view.top) * s->output.width;
            int shift = offset.x - view.left;
            ShapeRow visible = GetShapeRow(shape, y + offset.y, r.left + offset.x, r.right + offset.x);

            LONG x = visible.left - offset.x;
            LONG right = visible.right - offset.x;
            LONG solidLeft = std::max(visible.solidLeft - offset.x, x);
            LONG solidRight = std::min(visible.solidRight - offset.x, right);

            for (; x < right; ++x) {
                // Nothing is under the first piece so we dont have to bother with blending
                if (i == 0 && x == solidLeft && solidLeft < solidRight) {
                    std::copy_n(from + x, solidRight - x, to + x + shift);
                    x = solidRight - 1;
                    continue;
                }

                // Output buffer is always blendable so doing this for the pieces works suprisingly well
                uint32_t pixel = SoftenPixel(from[x], shape, visible, x + offset.x, y + offset.y);
                to[x + shift] = BlendPixel(to[x + shift], pixel);
            }
        }
    }

    return true;
}

POINT UnmovePoint(const State* s, POINT p) {
    p.x += s->view.left;
    p.y += s->view.top;

    if (!HasPieces(s)) {
        return p;
    }

    POINT closest = p;
    LONG closestDistance = 0x7FFFFFFF;

    for (int i = s->pieceCount - 1; i >= 0; --i) {
        const RECT& source = s->pieces[i].source;
        RECT r = MovedRect(s->pieces[i]);
        POINT moved = { p.x - s->pieces[i].offset.x, p.y - s->pieces[i].offset.y };

        if (IsStretched(s->pieces[i])) {
            moved.x = source.left + LONG(std::floor(double(p.x - r.left) * Width(source) / Width(r)));
            moved.y = source.top + LONG(std::floor(double(p.y - r.top) * Height(source) / Height(r)));
        }

        LONG distance = std::max({ r.left - p.x, p.x - r.right + 1, 0L }) + std::max({ r.top - p.y, p.y - r.bottom + 1, 0L });
        double coverage = GetCoverage(GetShape(s->pieces[i]), p.x, p.y);
        if (coverage <= 0) {
            distance = std::max(distance, LONG(1 - coverage));
        }

        // REALLY SLOW!!
        // like raycast level slow cause it effectively has to go through all pieces for a good match
        // although for the time being it seems to be fine? since it only includes visible stuff.
        if (distance == 0) {
            bool inside = moved.x >= 0 && moved.y >= 0 && moved.x < s->width && moved.y < s->height;
            if (inside && s->pixels && s->pixels[moved.y * s->width + moved.x] >> 24) {
                return moved;
            }
        }

        if (distance < closestDistance) {
            closestDistance = distance;
            closest = moved;
        }
    }

    return closest; // Cloest point in the window for a piece point.
}

POINT ScreenToWindow(const State* s, POINT p) {
    RECT window;
    GetWindowRect(s->hwnd, &window);
    return UnmovePoint(s, { p.x - window.left, p.y - window.top });
}

/// Window Logic

bool PresentWindow(HWND hwnd, HDC dc, POINT source, POINT* position, SIZE size, const RECT* changed = nullptr) {
    BLENDFUNCTION blend = {};
    UPDATELAYEREDWINDOWINFO info = {};

    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    info.cbSize = sizeof(info);
    info.pptDst = position;
    info.psize = &size;
    info.hdcSrc = dc;
    info.pptSrc = &source;
    info.pblend = &blend;
    info.dwFlags = ULW_ALPHA;
    info.prcDirty = changed; // relative to new stuff
    return UpdateLayeredWindowIndirect(hwnd, &info);
}

bool PresentMain(State* s, HDC dc, const RECT& window, const RECT& view) {
    POINT position = {
        window.left + view.left - s->view.left,
        window.top + view.top - s->view.top
    };

    RECT previous = s->view;
    s->view = view;
    s->isPresenting = true;

    bool ok = PresentWindow(
        s->hwnd, dc, {}, EqualRect(&view, &previous) ? nullptr : &position, { Width(view), Height(view) }
    );
    if (!ok) {
        s->view = previous;
    }

    s->isPresenting = false;
    return ok;
}

/// Piece Windows

// How many pieces share a window
int CountAttached(const State* s, int first) {
    int count = 1;
    while (first + count < s->pieceCount && s->pieces[first + count].attached) {
        ++count;
    }

    return count;
}

bool IsPlainArea(const State* s, const Piece* pieces, int count, const RECT& area) {
    int64_t size = 0;
    for (int i = 0; i < count; ++i) {
        const RECT& r = pieces[i].source;
        size += int64_t(Width(r)) * Height(r);

        bool inside = r.left >= 0 && r.top >= 0 && r.right <= s->width && r.bottom <= s->height;
        if (!inside || GetShape(pieces[i]).count > 0 || IsStretched(pieces[i]) || pieces[i].offset.x != pieces[0].offset.x || pieces[i].offset.y != pieces[0].offset.y) {
            return false;
        }
        
        // tiny opt for copying
        for (int j = 0; j < i; ++j) {
            RECT overlap;
            if (IntersectRect(&overlap, &r, &pieces[j].source)) {
                return false;
            }
        }
    }

    return size == int64_t(Width(area)) * Height(area);
}

void OrderPieceWindows(const State* s, const PieceWindow* windows, int count, HWND highest) {
    auto isOurs = [&](HWND hwnd) {
        return std::any_of(windows, windows + s->pieceWindowCount, [&](const PieceWindow& w) {
            return w.hwnd == hwnd;
        });
    };

    HWND above = GetWindow(highest, GW_HWNDPREV);
    while (above && isOurs(above)) {
        above = GetWindow(above, GW_HWNDPREV);
    }

    for (int i = count - 1; i >= 0; --i) {
        SetWindowPos(
            windows[i].hwnd, above ? above : HWND_TOP, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
        );
        above = windows[i].hwnd;
    }
}

LRESULT CALLBACK PieceProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

bool CreatePieceWindows(State* s, int count) {
    if (count <= s->pieceWindowCount) {
        return true;
    }

    auto* windows = static_cast<PieceWindow*>(std::realloc(s->pieceWindows, count * sizeof(PieceWindow)));
    if (!windows) {
        return false;
    }

    s->pieceWindows = windows;

    WNDCLASSW wc = {};
    wc.lpfnWndProc = PieceProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = PIECE_CLASS_NAME;
    RegisterClassW(&wc);

    DWORD topmost = GetWindowLongPtrW(s->hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST;
    while (s->pieceWindowCount < count) {
        HWND hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | topmost, // owned by core window so they are managed together
            PIECE_CLASS_NAME, L"", WS_POPUP,
            0, 0, 0, 0, s->hwnd, nullptr, wc.hInstance, nullptr
        );
        if (!hwnd) {
            return false;
        }

        s->pieceWindows[s->pieceWindowCount++] = { hwnd, {}, {}, {}, 0 };
    }

    return true;
}

bool IsSameArea(const PieceWindow& a, const PieceWindow& b) {
    return EqualRect(&a.source, &b.source) && std::equal(a.corners, a.corners + MAX_CORNERS, b.corners, [](POINT p, POINT q) {
        return p.x == q.x && p.y == q.y;
    });
}

void MatchPieceWindows(const State* s, PieceWindow* next, int groups) {
    int total = s->pieceWindowCount;
    auto take = [&](PieceWindow* to, bool matchSource) {
        // Mainly for matching the before windows and after windows
        // so content mostly looks right when new windows are created for splitting
        for (int i = 0; i < total && !to->hwnd; ++i) {
            PieceWindow& from = s->pieceWindows[i];
            if (from.hwnd && (!matchSource || IsSameArea(from, *to))) {
                to->hwnd = from.hwnd;
                to->picture = from.picture;
                from.hwnd = nullptr;
            }
        }
    };

    for (int i = 0; i < groups; ++i) {
        take(&next[i], true);
    }
    for (int i = 0; i < total; ++i) {
        take(&next[i], false);
    }
}

void HidePieceWindows(State* s, int from) {
    for (int i = from; i < s->shownPieceWindows; ++i) {
        ShowWindow(s->pieceWindows[i].hwnd, SW_HIDE);
        s->pieceWindows[i].picture = 0;
    }

    s->shownPieceWindows = std::min(s->shownPieceWindows, from);
}

uint64_t HashBlock(const uint32_t* pixels, int count) {
    uint32_t lanes[4] = { 1, 2, 3, 4 }; // todo: make less arbitrary :(
    auto mix = [](uint32_t lane, uint32_t pixel) {
        lane = (lane ^ pixel) * 0x9E3779B1u;
        return lane << 15 | lane >> 17;
    };

    int i = 0;
    for (; i + 4 <= count; i += 4) {
        lanes[0] = mix(lanes[0], pixels[i]);
        lanes[1] = mix(lanes[1], pixels[i + 1]);
        lanes[2] = mix(lanes[2], pixels[i + 2]);
        lanes[3] = mix(lanes[3], pixels[i + 3]);
    }
    for (; i < count; ++i) {
        lanes[0] = mix(lanes[0], pixels[i]);
    }

    return uint64_t(lanes[0] ^ lanes[2] * 0x85EBCA77u) << 32 | (lanes[1] ^ lanes[3] * 0xC2B2AE3Du);
}

bool FindChanges(State* s) { // Compares changes (vaguely)
    // while this is probably pretty bad, it does manage to help with performance and overdrawing where unecessary
    // as its a big problem with the natively rendered stuff (and would eventually) become
    // an issue for things like opengl rendererd stuff on top at higher res.
    
    if (s->compareDelay > 0) {
        --s->compareDelay;
        return false;
    }

    int columns = (s->width + BLOCK_WIDTH - 1) / BLOCK_WIDTH;
    bool isNew = s->shownSize.cx != s->width || s->shownSize.cy != s->height;
    if (isNew) { // Size mismatch?
        std::free(s->shownBlocks);
        std::free(s->rowChanges);
        s->shownBlocks = static_cast<uint64_t*>(std::malloc(size_t(columns) * s->height * sizeof(uint64_t)));
        s->rowChanges = static_cast<RowChange*>(std::malloc(s->height * sizeof(RowChange)));
        s->shownSize = {};
        if (!s->shownBlocks || !s->rowChanges) {
            return false;
        }

        s->shownSize = { s->width, s->height };
    }

    int64_t size = 0;
    for (int y = 0; y < s->height; ++y) { // Hashed pixels mismatch/change?
        const uint32_t* row = s->pixels + y * s->width;
        uint64_t* shown = s->shownBlocks + y * columns;
        RowChange change = {};

        for (int i = 0; i < columns; ++i) {
            int left = i * BLOCK_WIDTH;
            int right = std::min(left + BLOCK_WIDTH, s->width);
            uint64_t hash = HashBlock(row + left, right - left);

            if (isNew || hash != shown[i]) {
                shown[i] = hash;
                change.left = change.right > 0 ? change.left : left;
                change.right = right;
            }
        }

        s->rowChanges[y] = change;
        size += change.right - change.left;
    }

    if (!isNew && size > int64_t(s->width) * s->height * 3 / 4) {
        s->compareDelay = COMPARE_DELAY;
        s->shownSize = {};
    }

    return true;
}

uint64_t GetPicture(const Piece* pieces, int count, const RECT& area) {
    // gibberish
    uint64_t hash = 14695981039346656037ull;
    auto add = [&](std::initializer_list<LONG> values) {
        for (LONG value : values) {
            hash = (hash ^ uint32_t(value)) * 1099511628211ull;
        }
    };

    add({ Width(area), Height(area) });
    for (int i = 0; i < count; ++i) {
        const Piece& piece = pieces[i];
        add({ piece.source.left, piece.source.top, piece.source.right, piece.source.bottom });
        add({ piece.offset.x - area.left, piece.offset.y - area.top, piece.size.cx, piece.size.cy, piece.cornerCount }); // Also accounts for movements
        for (int j = 0; j < std::min(piece.cornerCount, MAX_CORNERS); ++j) {
            add({ piece.corners[j].x, piece.corners[j].y });
        }
    }

    return hash | 1; // Should be the same unless changed? might need to test with timings
}

RECT GetChangedArea(const State* s, const Piece* pieces, int count, const RECT& strip) {
    RECT changed = {};
    for (int i = 0; i < count; ++i) {
        RECT moved = MovedRect(pieces[i]);
        RECT r;
        if (!IntersectRect(&r, &moved, &strip)) {
            continue;
        }

        bool isStretched = IsStretched(pieces[i]);
        POINT offset = pieces[i].offset;
        LONG top = std::max(0L, isStretched ? pieces[i].source.top : r.top - offset.y);
        LONG bottom = std::min(LONG(s->height), isStretched ? pieces[i].source.bottom : r.bottom - offset.y);

        for (LONG y = top; y < bottom; ++y) {
            const RowChange& change = s->rowChanges[y];
            if (isStretched) {
                if (change.left < std::min(change.right, pieces[i].source.right) && change.right > pieces[i].source.left) {
                    UnionRect(&changed, &changed, &r);
                    break;
                }
                continue;
            }

            RECT row = {
                std::max(change.left + offset.x, r.left), y + offset.y,
                std::min(change.right + offset.x, r.right), y + offset.y + 1
            };
            if (change.left < change.right && row.left < row.right) {
                UnionRect(&changed, &changed, &row);
            }
        }
    }

    return changed;
}

bool SendPieces(State* s, HDC dc, const PieceWindow& to, const Piece* pieces, int count, POINT position, const RECT* changed) {
    const RECT& area = to.area;
    POINT source = { area.left - pieces[0].offset.x, area.top - pieces[0].offset.y };
    bool isPlain = IsPlainArea(s, pieces, count, area);

    if (!isPlain) {
        if (!DrawPieces(s, pieces, count, area, changed ? *changed : area)) {
            return false;
        }

        source = {};
        SelectObject(dc, s->output.bitmap);
    }

    RECT dirty = changed ? *changed : area;
    OffsetRect(&dirty, -area.left, -area.top);
    bool ok = PresentWindow(to.hwnd, dc, source, &position, { Width(area), Height(area) }, changed ? &dirty : nullptr);

    if (!isPlain) {
        GdiFlush();
        SelectObject(dc, s->bitmap);
    }

    return ok;
}

bool UpdatePieceWindow(State* s, HDC dc, const PieceWindow& to, const Piece* pieces, int count, POINT position, bool isSame) {
    // Mainly needing to do this as sending all the data and then clipping after
    // is really slow for larger resolution windows, so its kinda cheated
    // by sending differences in "strips" of pixels
    const RECT& area = to.area;
    auto getStrip = [&](LONG top) {
        return GetChangedArea(s, pieces, count, { area.left, top, area.right, std::min(top + STRIP_HEIGHT, area.bottom) });
    };

    int64_t size = 0;
    for (LONG top = area.top; isSame && top < area.bottom; top += STRIP_HEIGHT) {
        RECT changed = getStrip(top);
        size += int64_t(Width(changed)) * Height(changed);
    }

    if (!isSame || size > int64_t(Width(area)) * Height(area) / 2) {
        return SendPieces(s, dc, to, pieces, count, position, nullptr);
    }
    if (size == 0) {
        return UpdateLayeredWindow(to.hwnd, nullptr, &position, nullptr, nullptr, nullptr, 0, nullptr, 0);
    }

    bool ok = true;
    for (LONG top = area.top; ok && top < area.bottom; top += STRIP_HEIGHT) {
        RECT changed = getStrip(top);
        if (!IsRectEmpty(&changed)) {
            ok = SendPieces(s, dc, to, pieces, count, position, &changed);
        }
    }

    return ok;
}

bool PresentPieceWindows(State* s, HDC dc, const RECT& window) {
    int groups = 0;
    for (int i = 0; i < s->pieceCount; i += CountAttached(s, i)) {
        ++groups;
    }

    if (!CreatePieceWindows(s, groups)) {
        return false;
    }

    int total = s->pieceWindowCount;
    auto* next = static_cast<PieceWindow*>(std::calloc(total, sizeof(PieceWindow)));
    auto* previous = static_cast<HWND*>(std::malloc(total * sizeof(HWND)));
    if (!next || !previous) {
        std::free(next);
        std::free(previous);
        return false;
    }

    for (int i = 0; i < total; ++i) {
        previous[i] = s->pieceWindows[i].hwnd;
    }
    for (int i = 0, first = 0; i < groups; ++i, first += CountAttached(s, first)) {
        next[i].source = s->pieces[first].source;
        std::copy_n(s->pieces[first].corners, MAX_CORNERS, next[i].corners);
    }
    MatchPieceWindows(s, next, groups);
    bool canCompare = FindChanges(s);

    // Collect

    for (int i = 0, first = 0; i < groups; ++i) {
        const Piece* pieces = s->pieces + first;
        int count = CountAttached(s, first);
        first += count;

        RECT area = {};
        for (int j = 0; j < count; ++j) {
            RECT moved = MovedRect(pieces[j]);
            UnionRect(&area, &area, &moved);
        }
        if (IsRectEmpty(&area)) {
            area = { 0, 0, 1, 1 };
        }
        next[i].area = area;

        POINT position = {
            window.left - s->view.left + area.left,
            window.top - s->view.top + area.top
        };
        uint64_t picture = GetPicture(pieces, count, area);
        bool isSame = canCompare && picture == next[i].picture;
        next[i].picture = UpdatePieceWindow(s, dc, next[i], pieces, count, position, isSame) ? picture : 0;
    }
    for (int i = groups; i < total; ++i) {
        next[i].picture = 0;
    }

    // Reorder 
    bool isOrdered = groups <= s->shownPieceWindows;
    for (int i = 0; i < groups; ++i) {
        isOrdered = isOrdered && next[i].hwnd == previous[i];
    }
    if (!isOrdered) {
        HWND highest = s->shownPieceWindows > 0 ? previous[s->shownPieceWindows - 1] : s->hwnd;
        OrderPieceWindows(s, next, groups, highest);
    }

    for (int i = 0; i < total; ++i) {
        bool isVisible = IsWindowVisible(next[i].hwnd);
        if (isVisible != (i < groups)) {
            UINT posFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (i < groups ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
            SetWindowPos(
                next[i].hwnd, nullptr, 0, 0, 0, 0,
                posFlags
            );
        }
    }

    std::copy_n(next, total, s->pieceWindows);
    s->shownPieceWindows = groups;
    std::free(next);
    std::free(previous);

    RECT whole = WholeRect(s);
    bool isBlank = s->isSeparated && s->blankSize.cx == s->width && s->blankSize.cy == s->height;
    if (!isBlank && PrepareCanvasBuffer(&s->output, s->width, s->height, whole)) {
        // only if theyre all together
        SelectObject(dc, s->output.bitmap);
        PresentMain(s, dc, window, whole);
        SelectObject(dc, s->bitmap);
        s->blankSize = { s->width, s->height };
    }

    if (!s->isSeparated) {
        s->isTrackingMouse = false;
    }

    s->isSeparated = true;
    return true;
}

void MovePieceWindows(const State* s) {
    if (!s->isSeparated || IsIconic(s->hwnd)) {
        return;
    }

    RECT window;
    GetWindowRect(s->hwnd, &window);

    for (int i = 0; i < s->shownPieceWindows; ++i) {
        const PieceWindow& piece = s->pieceWindows[i];
        SetWindowPos(
            piece.hwnd, nullptr,
            window.left - s->view.left + piece.area.left,
            window.top - s->view.top + piece.area.top,
            0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER
        );
    }
}

void Present(State* s, HDC dc, const RECT& window) {
    bool canSeparate = s->usePieceWindows && s->isShown && (s->isSeparated || !s->isAnimating);
    if (canSeparate && HasPieces(s) && PresentPieceWindows(s, dc, window)) {
        return;
    }

    RECT view = s->view;
    if (!s->isDragging && !s->isMaximized && !IsZoomed(s->hwnd)) {
        view = PieceView(s);
    }

    RECT whole = WholeRect(s);
    if (HasPieces(s) || !EqualRect(&view, &whole)) {
        Piece piece = { whole, {} };
        bool hasPieces = s->pieceCount > 0;

        if (!DrawPieces(s, hasPieces ? s->pieces : &piece, hasPieces ? s->pieceCount : 1, view, view)) {
            return;
        }

        SelectObject(dc, s->output.bitmap);
    }

    PresentMain(s, dc, window, view);

    if (s->shownPieceWindows > 0) {
        HidePieceWindows(s, 0);
        s->isTrackingMouse = false;
    }

    // Stays separated when maximized, so that it's the same size when restored
    if (!s->isMaximized) {
        s->isSeparated = false;
    }

    s->blankSize = {};
}

void Render(State* s) {
    // The callback may itself want a redraw.
    if (!s->pixels || s->isRendering || IsIconic(s->hwnd)) {
        return;
    }

    if (s->isMaximized != bool(IsZoomed(s->hwnd))) {
        return;
    }

    // Mid-resize, UpdateLayeredWindow would restore the old size so we gotta account
    RECT window;
    GetWindowRect(s->hwnd, &window);

    if (Width(window) != Width(s->view) || Height(window) != Height(s->view)) {
        return;
    }

    s->isRendering = true; // Only rerender if matching

    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, s->bitmap);

    DrawBody(s, dc);
    if (!s->isFullscreen) {
        DrawTitleBar(s, dc);
    }

    GdiFlush();

    // undefined by default.... :(
    int titleRows = std::min(s->titleBarHeight, s->height);
    for (int i = 0; i < titleRows * s->width; ++i) {
        s->pixels[i] |= 0xFF000000;
    }

    if (!IsZoomed(s->hwnd) && !s->isFullscreen) {
        DrawTitleBarFrame(s);
    }
    DrawOverlay(s, dc);
    Present(s, dc, window);

    SelectObject(dc, old);
    DeleteDC(dc);

    s->isRendering = false;
}

// Goes back to one window, so that windows can animate it.
void JoinPieceWindows(State* s) {
    if (s->isSeparated && !s->isMaximized) {
        StartAnimation(s);
        s->isSeparated = false;
        Render(s);
    }
}

void SetHotButton(State* s, int button) {
    if (button == s->recentButton) {
        return;
    }

    if (s->recentButton != BUTTON_NONE) {
        s->fading[s->recentButton] = true;
        s->fadeStart[s->recentButton] = GetTickCount();
        SetTimer(s->hwnd, FADE_TIMER, 16, nullptr);
    }

    if (button != BUTTON_NONE) {
        s->fading[button] = false;
    }

    s->recentButton = button;
    Render(s);
}

LRESULT CheckHit(State* s, LPARAM lParam) {
    if (s->isFullscreen) {
        return HTCLIENT;
    }

    POINT p = ScreenToWindow(s, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });

    bool zoomed = IsZoomed(s->hwnd);
    int edge = zoomed || !s->isResizable ? 0 : Scale(s, BORDER_SIZE);
    int frame = zoomed ? 0 : FrameThickness(s);

    if (p.y >= frame && p.x < s->width - frame && ButtonAt(s, p.x, p.y) != BUTTON_NONE) {
        return HTCLIENT;
    }

    bool left = p.x < edge;
    bool right = p.x >= s->width - edge;

    if (p.y < edge) {
        return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    }

    if (p.y >= s->height - edge) {
        return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    }

    if (left) {
        return HTLEFT;
    }

    if (right) {
        return HTRIGHT;
    }

    if (p.y < s->titleBarHeight) {
        int iconRight = IconLeft(s) + GetSystemMetricsForDpi(SM_CXSMICON, s->dpi);
        return p.x < iconRight ? HTSYSMENU : HTCAPTION;
    }

    return HTCLIENT;
}

void GetLimits(const State* s, int minimum, int maximum, int fallback, LONG* lowest, LONG* highest) {
    if (minimum <= 0) {
        minimum = s->isResizable ? fallback : 1;
        if (maximum > 0) {
            minimum = std::min(minimum, maximum);
        }
    }

    *lowest = Scale(s, minimum);
    *highest = maximum > 0 ? Scale(s, std::max(minimum, maximum)) : 0x7FFF;
}

void CoverMonitor(HWND hwnd) {
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& r = monitor.rcMonitor;
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void GetSizeLimits(const State* s, SIZE* lowest, SIZE* highest) {
    GetLimits(s, s->minSize.cx, s->maxSize.cx, MIN_WIDTH, &lowest->cx, &highest->cx);
    GetLimits(s, s->minSize.cy, s->maxSize.cy, MIN_HEIGHT, &lowest->cy, &highest->cy);
}

// With WS_CAPTION, windows likes to be a pain in the ass
// and paired with borderless it decides to add an invisible frame to the window offscreen
// which gets in the way of our titlebar....
void LimitSize(State* s, MINMAXINFO* info) {
    if (s->isFullscreen) {
        return;
    }

    SIZE lowest, highest;
    GetSizeLimits(s, &lowest, &highest);

    // The limits are for the whole window, which can take up more or less space when in pieces
    SIZE extra = { Width(s->view) - s->width, Height(s->view) - s->height };
    if (s->isMaximized) {
        extra = { Width(s->normalView) - s->normalSize.cx, Height(s->normalView) - s->normalSize.cy };
    }

    // Its view is out of date when rescaling
    if (!s->isRescaling) {
        info->ptMinTrackSize = { std::max(1L, lowest.cx + extra.cx), std::max(1L, lowest.cy + extra.cy) };

        if (s->maxSize.cx > 0) {
            info->ptMaxTrackSize.x = std::max(1L, highest.cx + extra.cx);
        }
        if (s->maxSize.cy > 0) {
            info->ptMaxTrackSize.y = std::max(1L, highest.cy + extra.cy);
        }
    }

    // Cut off by borderless size on task bar
    // Otherwise it can be dragged offscreen and wouldnt be restorable
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);

    if (GetMonitorInfoW(MonitorFromWindow(s->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& work = monitor.rcWork;

        info->ptMaxPosition.x = work.left - monitor.rcMonitor.left;
        info->ptMaxPosition.y = work.top - monitor.rcMonitor.top;
        info->ptMaxSize.x = std::min(work.right - work.left, highest.cx);

        // invisible frame
        info->ptMaxSize.y = std::min(work.bottom - work.top - 1, highest.cy);
    }
}

void ReleaseButton(State* s, int x, int y) {
    int pressed = s->pressedButton;
    bool clicked = ButtonAt(s, x, y) == pressed;
    HWND hwnd = s->hwnd;

    s->pressedButton = BUTTON_NONE;
    ReleaseCapture();

    if (!clicked) {
        Render(s);
    } else if (pressed == BUTTON_CLOSE) {
        Render(s);
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    } else {
        s->recentButton = BUTTON_NONE;
        JoinPieceWindows(s);

        if (pressed == BUTTON_MINIMIZE) {
            ShowWindow(hwnd, SW_MINIMIZE);
        } else {
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        }
    }
}

void HandleSize(State* s, WPARAM type, LPARAM* lParam) {
    int w = LOWORD(*lParam);
    int h = HIWORD(*lParam);

    if (type == SIZE_MINIMIZED || w <= 0 || h <= 0) {
        s->isMinimized = type == SIZE_MINIMIZED;
        return;
    }

    bool wasMaximized = s->isMaximized;
    s->isMaximized = type == SIZE_MAXIMIZED;

    if (s->isMinimized || s->isMaximized != wasMaximized) {
        StartAnimation(s);
    } else if (s->isAnimating && (w != Width(s->view) || h != Height(s->view))) {
        EndAnimation(s);
    }

    SIZE size = { 
        w,
        h
    };
    RECT view = { 
        0,
        0,
        w,
        h
    };

    if (s->isMaximized) {
        if (!wasMaximized) {
            s->normalSize = { s->width, s->height };
            s->normalView = s->view;
        }
    } else if (HasPieces(s)) {
        RECT last = wasMaximized ? s->normalView : s->view;
        // Restore manually if outdated due to timer shenanigans.
        if (wasMaximized) {
            size = s->normalSize;
        } else if (s->isMinimized || s->isRescaling) {
            size = { s->width, s->height };
        } else {
            size.cx = std::max(1, w - Width(last) + s->width);
            size.cy = std::max(1, h - Height(last) + s->height);
        }

        view = { 
            last.left, 
            last.top, 
            last.left + w, 
            last.top + h 
        };
    }

    s->isMinimized = false;
    s->view = view;
    UpdateMetrics(s);

    if (!s->pixels || size.cx != s->width || size.cy != s->height) {
        CreateBuffer(s, size.cx, size.cy);
    }

    // General size of all pieces combined
    // which we need to report to prevent issues with frames with windows again..
    *lParam = MAKELPARAM(size.cx, size.cy);
}

/// Window Events
LRESULT HandleMessage(State* s, UINT msg, WPARAM wParam, LPARAM lParam) {
    HWND hwnd = s->hwnd;

    switch (msg) {
        case WM_NCCALCSIZE:
            return 0;

        case WM_NCACTIVATE:
            s->isWindowActive = wParam != FALSE;
            Render(s);

            // "Do not draw classic frame"
            // Why does this still exist ?
            return DefWindowProcW(hwnd, msg, wParam, -1);

        case WM_NCHITTEST:
            return CheckHit(s, lParam);

        case WM_GETMINMAXINFO:
            LimitSize(s, reinterpret_cast<MINMAXINFO*>(lParam));
            return 0;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                Render(s);
            }

            return 0;

        case WM_SHOWWINDOW:
            s->isShown = wParam != FALSE;
            if (s->isShown) {
                StartAnimation(s);
            } else if (s->isSeparated) {
                Render(s);
            }

            break;

        case WM_SYSCOMMAND: {
            WPARAM command = wParam & 0xFFF0;
            if (command == SC_MINIMIZE || command == SC_MAXIMIZE) {
                JoinPieceWindows(s);
            }

            break;
        }

        case WM_ENTERSIZEMOVE:
            if (s->isAnimating) {
                EndAnimation(s);
                Render(s);
            }

            s->isDragging = true;
            break;

        case WM_EXITSIZEMOVE:
            s->isDragging = false;
            Render(s);
            break;

        case WM_DPICHANGED: {
            UINT previous = s->dpi;
            s->dpi = HIWORD(wParam);
            LoadTitleBarResources(s);
            UpdateMetrics(s);

            if (HasPieces(s)) {
                s->isRescaling = true;
                CreateBuffer(s, MulDiv(s->width, s->dpi, previous), MulDiv(s->height, s->dpi, previous));
            }

            if (s->isFullscreen) {
                s->isRescaling = false;
                Render(s);
                return 0;
            }

            const RECT* r = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(
                hwnd, nullptr,
                r->left, r->top,
                r->right - r->left,
                r->bottom - r->top,
                SWP_NOZORDER | SWP_NOACTIVATE
            );
            s->isRescaling = false;

            return 0;
        }

        case WM_DISPLAYCHANGE: // Will need to resend everything (as it might get invalidated)
            s->shownSize = {};
            if (s->isFullscreen) {
                CoverMonitor(s->hwnd);
            }
            Render(s);
            break;

        case WM_SETTINGCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
            LoadTheme(s);
            Render(s);
            break;

        case WM_SETTEXT: {
            LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
            Render(s);
            return result;
        }

        case WM_SETICON: {
            LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
            if (wParam == ICON_SMALL) {
                s->iconSource = reinterpret_cast<HICON>(lParam);
                LoadTitleBarResources(s);
                Render(s);
            }

            return result;
        }

        case WM_TIMER:
            if (wParam == FADE_TIMER) {
                Render(s);

                // Clear fade
                if (std::none_of( s->fading, s->fading + BUTTON_COUNT, 
                    [](bool f) { 
                        return f; 
                    }
                )) {
                    KillTimer(hwnd, FADE_TIMER);
                }

                return 0;
            }

            if (wParam == ANIMATION_TIMER) {
                if (!s->isDragging) {
                    EndAnimation(s);
                    Render(s);
                }

                return 0;
            }

            break;

        case WM_MOUSEMOVE: {
            if (!s->isTrackingMouse) {
                TRACKMOUSEEVENT track = {};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = s->isSeparated && s->mouseWindow ? s->mouseWindow : hwnd;
                s->isTrackingMouse = TrackMouseEvent(&track);
            }

            SetHotButton(s, ButtonAt(
                s, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)
            ));

            return 0;
        }

        case WM_MOUSELEAVE:
            s->isTrackingMouse = false;
            SetHotButton(s, BUTTON_NONE);
            return 0;

        case WM_CAPTURECHANGED:
            s->pressedButton = BUTTON_NONE;
            Render(s);
            return 0;

        case WM_LBUTTONDOWN: {
            int button = ButtonAt(
                s, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)
            );

            if (button != BUTTON_NONE) {
                SetHotButton(s, button);
                SetCapture(hwnd);
                s->pressedButton = button;
                Render(s);
                return 0;
            }

            break;
        }

        case WM_LBUTTONUP:
            if (s->pressedButton != BUTTON_NONE) {
                ReleaseButton(
                    s, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)
                );

                return 0;
            }

            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

State* StoredState(HWND hwnd) {
    return reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, 0));
}

State* CreateState(HWND hwnd, const Options& options) {
    // Hacky allocation outside of C++rt
    State* s = static_cast<State*>(std::calloc(1, sizeof(State)));
    if (!s) {
        return nullptr;
    }

    s->hwnd = hwnd;
    s->paint = options.paint;
    s->overlay = options.overlay;
    s->message = options.message;
    s->user = options.user;
    s->usePieceWindows = options.pieceWindows;
    s->minSize = { options.minWidth, options.minHeight };
    s->maxSize = { options.maxWidth, options.maxHeight };
    s->isResizable = options.resizable;
    s->iconSource = options.icon;
    s->titlePosition = options.titlePosition;
    s->palette = options.palette;
    s->recentButton = BUTTON_NONE;
    s->pressedButton = BUTTON_NONE;
    s->dpi = GetDpiForWindow(hwnd);

    LoadTheme(s);
    LoadFontFace(options.titleFont, &s->titleFont);
    LoadTitleBarResources(s);
    UpdateMetrics(s);

    return s;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        State* s = CreateState(
            hwnd, *static_cast<const Options*>(create->lpCreateParams)
        );

        if (!s) {
            return FALSE;
        }

        SetWindowLongPtrW(hwnd, 0, reinterpret_cast<LONG_PTR>(s));
    }

    State* s = StoredState(hwnd);
    // If before WM_NCCREATE:
    if (!s) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    if (s->isPresenting && (msg == WM_WINDOWPOSCHANGING || msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE || msg == WM_MOVE)) {
        return 0;
    }

    if (msg == WM_MOVE) {
        MovePieceWindows(s);
    }

    if (msg == WM_SIZE) {
        HandleSize(s, wParam, &lParam);
    } else if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL) {
        POINT p = UnmovePoint(s, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
        lParam = MAKELPARAM(p.x, p.y);
    }

    LRESULT result = 0;
    bool handled = s->message && s->message(hwnd, msg, wParam, lParam, &result, s->user);

    // Destroyed? Goodbye!
    s = StoredState(hwnd);

    // Handle by default if not handled.
    if (!handled) {
        result = s ? HandleMessage(s, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (msg == WM_NCDESTROY && s) {
        SetWindowLongPtrW(hwnd, 0, 0);
        FreeTitleBarResources(s);
        FreeFontFace(&s->titleFont);

        if (s->bitmap) {
            DeleteObject(s->bitmap);
        }

        FreeCanvasBuffer(&s->output);
        std::free(s->pieces);
        std::free(s->awaitedPieces);
        std::free(s->pieceWindows);
        std::free(s->shownBlocks);
        std::free(s->rowChanges);
        std::free(s);
    }

    return result;
}

LRESULT CALLBACK PieceProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    // Just a general callback for all the mini windows
    // to move it to the main one
    // maybe adding support for individual piece procs might be useful
    // although it would unfocus others probably and be weird
    HWND main = GetWindow(hwnd, GW_OWNER);
    State* s = main ? StoredState(main) : nullptr;
    if (!s) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    bool isMouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
    bool isFrameMouse = msg >= WM_NCMOUSEMOVE && msg <= WM_NCXBUTTONDBLCLK;
    if ((isMouse || isFrameMouse) && !IsWindowEnabled(main)) {
        return 0;
    }

    if (isFrameMouse || msg == WM_NCHITTEST || msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
        return SendMessageW(main, msg, wParam, lParam);
    }

    if (isMouse) {
        if (s->mouseWindow != hwnd) {
            s->mouseWindow = hwnd;
            s->isTrackingMouse = false;
        }

        POINT p = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        MapWindowPoints(hwnd, main, &p, 1);
        return SendMessageW(main, msg, wParam, MAKELPARAM(p.x, p.y));
    }

    switch (msg) {
        case WM_SETCURSOR:
            return SendMessageW(main, msg, reinterpret_cast<WPARAM>(main), lParam);

        case WM_MOUSELEAVE:
            return s->mouseWindow == hwnd ? SendMessageW(main, msg, wParam, lParam) : 0;

        case WM_MOUSEACTIVATE:
            if (IsWindowEnabled(main)) {
                SetForegroundWindow(main);
            }

            return MA_NOACTIVATE;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void CenterWindow(HWND hwnd, bool horizontal, bool vertical) {
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        return;
    }
    RECT window;
    GetWindowRect(hwnd, &window);

    const RECT& work = monitor.rcWork;
    int x = horizontal ? work.left + std::max(0, (Width(work) - Width(window)) / 2) : window.left;
    int y = vertical ? work.top + std::max(0, (Height(work) - Height(window)) / 2) : window.top;
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

uint32_t Fade(uint32_t pixel, uint32_t keep) {
    uint32_t result = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        result |= (((pixel >> shift & 255) * keep + 127) / 255) << shift;
    }

    return result;
}

RECT Clip(const Canvas& canvas, const RECT& r) {
    return {
        std::max(r.left, 0L),
        std::max(r.top, 0L),
        std::min(r.right, LONG(canvas.width)),
        std::min(r.bottom, LONG(canvas.height))
    };
}

uint32_t SampleAlpha(const Image& image, int64_t x, int64_t y) {
    x = std::max<int64_t>(0, std::min(x, int64_t(image.width - 1) * 256));
    y = std::max<int64_t>(0, std::min(y, int64_t(image.height - 1) * 256));

    int x0 = int(x >> 8);
    int y0 = int(y >> 8);
    int x1 = std::min(x0 + 1, image.width - 1);
    int y1 = std::min(y0 + 1, image.height - 1);
    uint32_t fx = uint32_t(x & 255);
    uint32_t fy = uint32_t(y & 255);

    auto alpha = [&](int ix, int iy) {
        return image.pixels[iy * image.width + ix] >> 24;
    };

    uint32_t top = alpha(x0, y0) * (256 - fx) + alpha(x1, y0) * fx;
    uint32_t bottom = alpha(x0, y1) * (256 - fx) + alpha(x1, y1) * fx;

    // Bilinear alpha at 1/256ths of a pixel
    return (top * (256 - fy) + bottom * fy + 32768) >> 16;
}

bool DecodeImage(IWICImagingFactory* factory, const wchar_t* path, Image* image) {
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapSource* source = nullptr;
    UINT w = 0;
    UINT h = 0;
    uint32_t* pixels = nullptr;

    // Cursed...
    bool ok =
        // Try to get decoder
        SUCCEEDED(factory->CreateDecoderFromFilename(
            path, nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder
        )) &&
        // Validate decodeable image
        SUCCEEDED(decoder->GetFrame(0, &frame)) && // todo: animatable images? although you can re-cut per frame 
        SUCCEEDED(WICConvertBitmapSource(
            GUID_WICPixelFormat32bppPBGRA, frame, &source
        )) &&
        // Clamp size check
        SUCCEEDED(source->GetSize(&w, &h)) &&
        w > 0 && h > 0 && w <= 0x7FFFFFFF / 4 / h;

    if (ok) {
        pixels = static_cast<uint32_t*>(std::malloc(size_t(w) * h * 4));
    }

    ok = pixels && SUCCEEDED(source->CopyPixels(
        nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(pixels)
    ));

    if (ok) {
        *image = { pixels, int(w), int(h) };
    } else {
        std::free(pixels);
    }

    if (source) {
        source->Release();
    }

    if (frame) {
        frame->Release();
    }

    if (decoder) {
        decoder->Release();
    }

    return ok;
}

State* GetState(HWND hwnd) {
    auto proc = reinterpret_cast<WNDPROC>(
        GetClassLongPtrW(hwnd, GCLP_WNDPROC)
    );

    return proc == WindowProc ? StoredState(hwnd) : nullptr;
}

} /// End Global Namespace

bool EnableDPIAwareness() {
    return SetProcessDpiAwarenessContext(
        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    );
}

HWND CreateWPPWindow(const Options& options) {
    HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.lpszClassName = CLASS_NAME;
    wc.cbWndExtra = sizeof(State*);

    // todo: support multiple windows with the same class name
    WNDCLASSW existing = {};
    if (!RegisterClassW(&wc) && (!GetClassInfoW(instance, CLASS_NAME, &existing) || existing.lpfnWndProc != WindowProc)) {
        return nullptr;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | (options.topmost ? WS_EX_TOPMOST : 0),
        CLASS_NAME,
        options.title,
        WS_POPUP |
        WS_CAPTION | // Needed for animations
        WS_SYSMENU |
        (options.resizable ? WS_THICKFRAME : 0) |
        (options.minimizeButton ? WS_MINIMIZEBOX : 0) |
        (options.maximizeButton && options.resizable ? WS_MAXIMIZEBOX : 0),
        options.x == CENTERED ? 0 : options.x,
        options.y == CENTERED ? 0 : options.y,
        options.width, options.height,
        nullptr,
        nullptr,
        instance,
        const_cast<Options*>(&options)
    );

    if (!hwnd) {
        return nullptr;
    }

    // WS_CAPTION adds rounded corners somehow? so we need to adjust.
    SetWindowTheme(hwnd, L"", L"");

    State* s = GetState(hwnd);
    if (!s) {
        return hwnd;
    }

    // Adjust for DPI.
    SIZE lowest, highest;
    GetSizeLimits(s, &lowest, &highest);
    SetWindowPos(
        hwnd, nullptr, 0, 0,
        std::max(lowest.cx, std::min(LONG(Scale(s, options.width)), highest.cx)),
        std::max(lowest.cy, std::min(LONG(Scale(s, options.height)), highest.cy)),
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
    );
    CenterWindow(hwnd, options.x == CENTERED, options.y == CENTERED);

    if (!s->pixels) {
        RECT client;
        GetClientRect(hwnd, &client);
        CreateBuffer(s, client.right, client.bottom);
        s->view = WholeRect(s);
        Render(s);
    }

    return hwnd;
}

void Redraw(HWND hwnd) {
    if (State* s = GetState(hwnd)) {
        Render(s);
    }
}

void SetPalette(HWND hwnd, const Palette& palette) {
    if (State* s = GetState(hwnd)) {
        s->palette = palette;
        Render(s);
    }
}

void SetFullscreen(HWND hwnd, bool fullscreen) {
    State* s = GetState(hwnd);
    if (!s || s->isFullscreen == fullscreen || IsZoomed(hwnd) || IsIconic(hwnd)) {
        return;
    }

    SetPieces(hwnd, nullptr, 0);

    // The taskbar only gets out of the way of windows without a caption
    if (fullscreen) {
        GetWindowRect(hwnd, &s->windowedRect);
        s->windowedStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
        s->isFullscreen = true;
        UpdateMetrics(s);
        SetWindowLongPtrW(hwnd, GWL_STYLE, s->windowedStyle & ~(WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX));
        CoverMonitor(hwnd);
    } else {
        const RECT& r = s->windowedRect;
        LONG_PTR changed = WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX;
        s->isFullscreen = false;
        UpdateMetrics(s);
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | (s->windowedStyle & changed));
        SetWindowPos(hwnd, nullptr, r.left, r.top, Width(r), Height(r), SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    Render(s);
}

bool IsFullscreen(HWND hwnd) {
    State* s = GetState(hwnd);
    return s && s->isFullscreen;
}

RECT GetBodyRect(HWND hwnd) {
    State* s = GetState(hwnd);

    if (!s) {
        return {};
    }

    return {
        0,
        s->titleBarHeight,
        s->width,
        s->titleBarHeight + BodyHeight(s)
    };
}

RECT GetTitleRect(HWND hwnd) {
    State* s = GetState(hwnd);
    return s ? TitleRect(s) : RECT{};
}

RECT GetButtonsRect(HWND hwnd) {
    State* s = GetState(hwnd);
    return s ? RECT{ ButtonsLeft(s), 0, s->width, s->titleBarHeight } : RECT{};
}

int Scale(HWND hwnd, int value)
{
    return MulDiv(value, GetDpiForWindow(hwnd), DPI_SCALE);
}

void SetPieces(HWND hwnd, const Piece* pieces, int count) {
    State* s = GetState(hwnd);
    if (!s) {
        return;
    }

    if (count > 0) {
        auto* copy = static_cast<Piece*>(std::realloc(s->awaitedPieces, count * sizeof(Piece)));
        if (!copy) {
            return;
        }

        std::copy_n(pieces, count, copy);
        s->awaitedPieces = copy;
    }

    s->awaitedCount = std::max(0, count);
    s->isAwaitingPieces = true;

    if (CanChangePieces(s)) {
        ApplyPieces(s);
    }
}

bool IsAnimating(HWND hwnd) {
    State* s = GetState(hwnd);
    return s && s->isAnimating;
}

POINT GetWindowPoint(HWND hwnd, POINT screen) {
    State* s = GetState(hwnd);
    return s ? ScreenToWindow(s, screen) : screen;
}

bool LoadFontFace(const Font& font, FontFace* face) {
    *face = {};
    face->size = font.size;

    if (font.file) {
        wchar_t* path = FullPath(font.file);

        if (path && FetchFontFile(path, font.name, &face->font) && AddFontResourceExW(path, FR_PRIVATE, nullptr)) {
            face->file = path;
        } else {
            std::free(path);
            face->font = {};
        }
        // i hate lpwide strings i hate lpwide strings i hate lpwide strings
    } else if (font.name) {
        face->font.lfWeight = FW_NORMAL;
        face->font.lfCharSet = DEFAULT_CHARSET;
        lstrcpynW(face->font.lfFaceName, font.name, LF_FACESIZE);
    }

    if (face->font.lfFaceName[0] && FontExists(face->font)) {
        return true;
    }

    FreeFontFace(face);
    face->size = font.size;
    return false;
}

void FreeFontFace(FontFace* face) {
    if (face->file) {
        RemoveFontResourceExW(face->file, FR_PRIVATE, nullptr);
        std::free(face->file);
    }

    *face = {};
}

void MakeOpaque(const Canvas& canvas) {
    GdiFlush();

    for (int y = 0; y < canvas.height; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        for (int x = 0; x < canvas.width; ++x) {
            row[x] |= 0xFF000000;
        }
    }
}

void CutRect(const Canvas& canvas, const RECT& rect) {
    RECT r = Clip(canvas, rect);
    for (LONG y = r.top; y < r.bottom && r.left < r.right; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        std::fill(row + r.left, row + r.right, 0u);
    }
}

void CutEllipse(const Canvas& canvas, const RECT& bounds) {
    float rx = (bounds.right - bounds.left) / 2.0f;
    float ry = (bounds.bottom - bounds.top) / 2.0f;

    if (rx <= 0 || ry <= 0) {
        return;
    }

    RECT r = Clip(canvas, bounds);
    for (LONG y = r.top; y < r.bottom; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        float ny = (y + 0.5f - bounds.top - ry) / ry;

        for (LONG x = r.left; x < r.right; ++x) {
            float nx = (x + 0.5f - bounds.left - rx) / rx;
            float d = nx * nx + ny * ny - 1;

            // Roughly distance to edge in pixels
            // ellipses suck
            float gx = 2 * nx / rx;
            float gy = 2 * ny / ry;
            float slope = std::sqrt(gx * gx + gy * gy);
            float keep = slope > 0 ? 0.5f + d / slope : 0.0f;

            if (keep <= 0) {
                row[x] = 0;
            } else if (keep < 1) {
                row[x] = Fade(row[x], uint32_t(keep * 255 + 0.5f));
            }
        }
    }
}

void CutRegion(const Canvas& canvas, HRGN region) {
    DWORD size = GetRegionData(region, 0, nullptr);
    auto* data = static_cast<RGNDATA*>(size ? std::malloc(size) : nullptr);

    if (data && GetRegionData(region, size, data)) {
        auto* rects = reinterpret_cast<const RECT*>(data->Buffer);
        for (DWORD i = 0; i < data->rdh.nCount; ++i) {
            CutRect(canvas, rects[i]);
        }
    }

    std::free(data);
}

void CutImage(const Canvas& canvas, const RECT& dest, const Image& image) {
    int64_t w = dest.right - dest.left;
    int64_t h = dest.bottom - dest.top;

    if (!image.pixels || w <= 0 || h <= 0) {
        return;
    }

    RECT r = Clip(canvas, dest);
    for (LONG y = r.top; y < r.bottom; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        int64_t v = (2 * int64_t(y - dest.top) + 1) * image.height * 128 / h - 128;

        for (LONG x = r.left; x < r.right; ++x) {
            int64_t u = (2 * int64_t(x - dest.left) + 1) * image.width * 128 / w - 128;
            row[x] = Fade(row[x], 255 - SampleAlpha(image, u, v));
        }
    }
}

bool LoadImageFile(const wchar_t* path, Image* image) {
    bool ok = false;
    IWICImagingFactory* factory = nullptr;
    *image = {};
    
    // might fail
    bool initialized = SUCCEEDED(
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)
    );

    if (SUCCEEDED(CoCreateInstance(
        CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_IWICImagingFactory, reinterpret_cast<void**>(&factory)
    ))) {
        ok = DecodeImage(factory, path, image);
        factory->Release();
    }

    if (initialized) {
        CoUninitialize();
    }

    return ok;
}

void FreeImage(Image* image) {
    std::free(image->pixels);
    *image = {};
}

} /// End WPP Namespace
