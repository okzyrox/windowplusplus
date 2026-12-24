#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_text.h"

#include <algorithm>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

namespace wpp::text { // Begin WPP::Text Namespace
namespace { // Begin Global Namespace

constexpr int DEFAULT_SIZE = 14;

HFONT CreateLabelFont(const Canvas& canvas, const TextStyle& style) {
    LOGFONTW font = {};
    int size = style.size;

    if (style.font) {
        font = style.font->font;
        size = size > 0 ? size : style.font->size;
    }

    if (!font.lfFaceName[0]) {
        font.lfWeight = FW_NORMAL;
        lstrcpynW(font.lfFaceName, L"Segoe UI", LF_FACESIZE);
    }

    if (style.weight > 0) {
        font.lfWeight = style.weight;
    }

    font.lfHeight = -std::max(1, MulDiv(size > 0 ? size : DEFAULT_SIZE, canvas.dpi, 96));
    font.lfWidth = 0;
    font.lfCharSet = DEFAULT_CHARSET;
    font.lfQuality = ANTIALIASED_QUALITY; // the cleartype colored edges cant be transparent

    return CreateFontIndirectW(&font);
}

UINT GetFormat(const TextStyle& style) {
    UINT format = DT_NOPREFIX | DT_NOCLIP | (style.wrap ? DT_WORDBREAK : DT_END_ELLIPSIS);

    switch (style.align) {
        case Align::Left:
            return format | DT_LEFT;
        case Align::Center:
            return format | DT_CENTER;
        case Align::Right:
            return format | DT_RIGHT;
    }

    return format;
}

SIZE MeasureText(HDC dc, const wchar_t* text, const TextStyle& style, int width) {
    RECT r = { 0, 0, style.wrap && width > 0 ? width : 0x7FFF, 0 };
    DrawTextW(dc, text, -1, &r, DT_NOPREFIX | DT_CALCRECT | (style.wrap ? DT_WORDBREAK : 0));
    return { r.right, r.bottom };
}

uint32_t MultiplyByte(uint32_t a, uint32_t b) {
    uint32_t product = a * b + 128;
    return (product + (product >> 8)) >> 8;
}

uint32_t BlendText(uint32_t under, COLORREF color, uint32_t alpha) {
    uint32_t keep = 255 - alpha;
    uint32_t a = alpha + MultiplyByte(under >> 24, keep);
    uint32_t r = MultiplyByte(GetRValue(color), alpha) + MultiplyByte(under >> 16 & 255, keep);
    uint32_t g = MultiplyByte(GetGValue(color), alpha) + MultiplyByte(under >> 8 & 255, keep);
    uint32_t b = MultiplyByte(GetBValue(color), alpha) + MultiplyByte(under & 255, keep);
    return a << 24 | std::min(r, a) << 16 | std::min(g, a) << 8 | std::min(b, a);
}

void DrawMask(HDC dc, const Canvas& canvas, const wchar_t* text, const TextStyle& style, const RECT& layout, const RECT& bounds) {
    int width = bounds.right - bounds.left;
    int height = bounds.bottom - bounds.top;
    void* bits = nullptr;

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;

    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) {
        return;
    }

    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT r = layout;
    OffsetRect(&r, -bounds.left, -bounds.top);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, text, -1, &r, GetFormat(style));
    GdiFlush(); // Also for anything drawn to the canvas before this

    const uint32_t* mask = static_cast<const uint32_t*>(bits);
    for (int y = 0; y < height; ++y) {
        uint32_t* row = canvas.pixels + (bounds.top + y) * canvas.stride + bounds.left;

        for (int x = 0; x < width; ++x) { // Brightness is used as alpha
            // as transparency is already masked out by the window (hack)
            uint32_t alpha = MultiplyByte(mask[y * width + x] & 255, style.opacity);
            if (alpha > 0) {
                row[x] = BlendText(row[x], style.color, alpha);
            }
        }
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
}

} // End Global Namespace

void DrawLabel(const Canvas& canvas, const wchar_t* text, const RECT& area, const TextStyle& style) {
    int width = area.right - area.left;
    if (!text || !*text || width <= 0 || area.bottom <= area.top || style.opacity == 0) {
        return;
    }

    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateLabelFont(canvas, style);
    HGDIOBJ old = SelectObject(dc, font);

    SIZE size = MeasureText(dc, text, style, width);
    LONG spareHeight = area.bottom - area.top - size.cy;
    LONG top = area.top;
    if (style.verticalAlign != VerticalAlign::Top) {
        top += style.verticalAlign == VerticalAlign::Center ? spareHeight / 2 : spareHeight;
    }

    LONG textWidth = std::min(size.cx, LONG(width));
    LONG left = area.left;
    if (style.align != Align::Left) {
        left += style.align == Align::Center ? (width - textWidth) / 2 : width - textWidth;
    }

    TEXTMETRICW metrics = {};
    GetTextMetricsW(dc, &metrics);
    LONG overhang = metrics.tmHeight / 3; // sides

    RECT layout = { 
        area.left, 
        top, 
        area.right, 
        top + size.cy
    };
    RECT bounds = {
        std::max(0L, left - overhang),
        std::max({ 0L, area.top, top }),
        std::min(LONG(canvas.width), left + textWidth + overhang),
        std::min({ LONG(canvas.height), area.bottom, top + size.cy })
    };

    if (bounds.left < bounds.right && bounds.top < bounds.bottom) {
        DrawMask(dc, canvas, text, style, layout, bounds);
    }

    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
}

SIZE MeasureLabel(const Canvas& canvas, const wchar_t* text, const TextStyle& style, int width) {
    if (!text || !*text) {
        return {};
    }

    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateLabelFont(canvas, style);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size = MeasureText(dc, text, style, width);

    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);

    return size;
}

}
