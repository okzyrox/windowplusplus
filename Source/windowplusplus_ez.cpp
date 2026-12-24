#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_ez.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

namespace wpp::ez { // Begin WPP::EZ Namespace
namespace { // Begin Global Namespace

const wchar_t* VIEW_PROP = L"WPPSplitView";

constexpr UINT_PTR RESTORE_TIMER = 0x53504C56;

/// Scaled by DPI
constexpr int MIN_WIDTH = 200;
constexpr int MIN_HEIGHT = 80;
constexpr int BUTTONS_WIDTH = 142; // Est: All of the title bar buttons

struct Grid {
    int columns;
    int rows;
    SIZE gap;
};

struct SplitView {
    HWND hwnd;
    PaintCallback paint;
    PaintCallback overlay;
    MessageCallback message;
    void* user;

    Grid grid;
    Grid awaitedGrid;
    bool splitTitleBar;
    SIZE closedSize; // gapless

    bool isCreating;
    bool isStretching;
    bool isDragging;
    bool isRestored;
};

struct Axis {
    int count;
    int gap;
    int length; // gapless
};

/// Layout

Axis MakeAxis(int count, int gap, int length) {
    int gaps = count - 1;
    if (gaps > 0) {
        gap = std::min(gap, std::max(0, length - count) / gaps);
    }

    return { count, gap, length - gap * gaps };
}

int PartEdge(const Axis& axis, int index) {
    return MulDiv(axis.length, index, axis.count);
}

int PartStart(const Axis& axis, int index) {
    return PartEdge(axis, index) + axis.gap * index;
}

int PartLength(const Axis& axis, int index) {
    return PartEdge(axis, index + 1) - PartEdge(axis, index);
}

bool RemoveGaps(const Axis& axis, LONG* position) {
    for (int i = 0; i < axis.count; ++i) {
        int offset = *position - PartStart(axis, i);

        if (offset >= 0 && offset < PartLength(axis, i)) {
            *position = PartEdge(axis, i) + offset;
            return true;
        }
    }

    return false; // in a gap probably
}

void GetBodyAxes(const SplitView* v, Axis* x, Axis* y) {
    RECT body = GetBodyRect(v->hwnd);
    *x = MakeAxis(v->grid.columns, v->grid.gap.cx, body.right - body.left);
    *y = MakeAxis(v->grid.rows, v->grid.gap.cy, body.bottom - body.top);
}

SIZE MinClosedSize(const SplitView* v) {
    int width = v->splitTitleBar ? std::max(MIN_WIDTH, BUTTONS_WIDTH * v->grid.columns) : MIN_WIDTH;
    return { Scale(v->hwnd, width), Scale(v->hwnd, MIN_HEIGHT) };
}

SIZE TotalGap(const SplitView* v) {
    return { v->grid.gap.cx * (v->grid.columns - 1), v->grid.gap.cy * (v->grid.rows - 1) };
}

/// Drawing

void CutColumnGaps(const Canvas& canvas, const Axis& x) {
    for (int i = 1; i < x.count; ++i) {
        int right = PartStart(x, i);
        CutRect(canvas, { right - x.gap, 0, right, canvas.height });
    }
}

void PaintSplit(HWND hwnd, const Canvas& canvas, void* user) {
    const SplitView* v = static_cast<SplitView*>(user);
    Axis x = MakeAxis(v->grid.columns, v->grid.gap.cx, canvas.width);
    Axis y = MakeAxis(v->grid.rows, v->grid.gap.cy, canvas.height);

    Canvas content = canvas;
    content.width = x.length;
    content.height = y.length;

    if (v->paint) {
        IntersectClipRect(canvas.dc, 0, 0, content.width, content.height);
        v->paint(hwnd, content, v->user);
        GdiFlush();
    } else {
        for (int row = 0; row < content.height; ++row) {
            std::fill_n(content.pixels + row * content.stride, content.width, 0xFFFFFFFF);
        }
    }

    for (int row = y.count - 1; row >= 0; --row) {
        for (int line = PartEdge(y, row + 1) - 1; line >= PartEdge(y, row); --line) {
            // Only right and down for now, going upwards is painful
            const uint32_t* from = canvas.pixels + line * canvas.stride;
            uint32_t* to = canvas.pixels + (line + y.gap * row) * canvas.stride;

            for (int column = x.count - 1; column >= 0; --column) {
                std::memmove(
                    to + PartStart(x, column),
                    from + PartEdge(x, column),
                    PartLength(x, column) * sizeof(uint32_t)
                );
            }
        }
    }

    CutColumnGaps(canvas, x);
    for (int i = 1; i < y.count; ++i) {
        int bottom = PartStart(y, i);
        CutRect(canvas, { 0, bottom - y.gap, canvas.width, bottom });
    }
}

void SplitTitleBar(const SplitView* v, const Canvas& canvas) {
    Canvas title = canvas;
    Axis x = MakeAxis(v->grid.columns, v->grid.gap.cx, canvas.width);

    title.height = std::min(int(GetBodyRect(v->hwnd).top), canvas.height);

    int buttons = x.length - Scale(v->hwnd, BUTTONS_WIDTH);
    for (int line = 0; line < title.height; ++line) {
        uint32_t* pixels = title.pixels + line * title.stride;
        // Should nicely split the text over the gaps, not including buttons tho
        for (int column = x.count - 1; column > 0; --column) {
            int start = PartEdge(x, column);
            int end = std::min(PartEdge(x, column + 1), buttons);

            if (end > start) {
                std::memmove(
                    pixels + PartStart(x, column),
                    pixels + start,
                    (end - start) * sizeof(uint32_t)
                );
            }
        }
    }

    CutColumnGaps(title, x);
}

void PaintSplitOverlay(HWND hwnd, const Canvas& canvas, void* user) {
    const SplitView* v = static_cast<SplitView*>(user);
    if (v->splitTitleBar) {
        SplitTitleBar(v, canvas);
    }

    if (v->overlay) {
        v->overlay(hwnd, canvas, v->user);
    }
}

/// Window Logic

SplitView* GetView(HWND hwnd) {
    return static_cast<SplitView*>(GetPropW(hwnd, VIEW_PROP));
}

SIZE GetWindowSize(HWND hwnd) {
    RECT rect = {};
    GetWindowRect(hwnd, &rect);
    return { rect.right - rect.left, rect.bottom - rect.top };
}

void SetClosedSize(SplitView* v, SIZE window) {
    SIZE gaps = TotalGap(v);
    SIZE min = MinClosedSize(v);
    v->closedSize.cx = std::max(window.cx - gaps.cx, min.cx);
    v->closedSize.cy = std::max(window.cy - gaps.cy, min.cy);
}

bool CanResize(const SplitView* v) {
    return !v->isCreating && !v->isDragging && v->isRestored && !IsZoomed(v->hwnd) && !IsIconic(v->hwnd);
}

void ApplyGrid(SplitView* v) {
    HWND hwnd = v->hwnd;
    SIZE before = GetWindowSize(hwnd);

    if (CanResize(v)) {
        v->grid = v->awaitedGrid;
        SIZE gaps = TotalGap(v);
        SIZE min = MinClosedSize(v);
        v->closedSize.cx = std::max(v->closedSize.cx, min.cx);
        v->closedSize.cy = std::max(v->closedSize.cy, min.cy);

        v->isStretching = true;
        SetWindowPos(
            hwnd, nullptr, 0, 0,
            v->closedSize.cx + gaps.cx,
            v->closedSize.cy + gaps.cy,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
        );
        v->isStretching = false;
    }

    SIZE after = GetWindowSize(hwnd);
    if (before.cx == after.cx && before.cy == after.cy) {
        Redraw(hwnd);
    }
}

void LimitDrag(const SplitView* v, WPARAM edge, RECT* rect) {
    SIZE min = MinClosedSize(v);
    SIZE gaps = TotalGap(v);
    LONG width = std::max(rect->right - rect->left, min.cx + gaps.cx);
    LONG height = std::max(rect->bottom - rect->top, min.cy + gaps.cy);

    if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT) {
        rect->left = rect->right - width;
    } else {
        rect->right = rect->left + width;
    }

    if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT) {
        rect->top = rect->bottom - height;
    } else {
        rect->bottom = rect->top + height;
    }
}

void TrackSize(SplitView* v, WPARAM type, LPARAM size) {
    if (type != SIZE_RESTORED) {
        v->isRestored = false;
        KillTimer(v->hwnd, RESTORE_TIMER);
    } else if (!v->isRestored) {
        // Wait for timers to finish any possible animations then apply the grid size
        // otherwise the window slowly becomes offset in size...
        SetTimer(v->hwnd, RESTORE_TIMER, 10, nullptr);
    } else if (!v->isStretching) {
        SetClosedSize(v, { LOWORD(size), HIWORD(size) });
    }
}

bool OnSplitMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result, void* user) {
    SplitView* v = static_cast<SplitView*>(user);
    MessageCallback message = v->message;
    void* messageUser = v->user;

    switch (msg) {
        case WM_NCCREATE:
            v->hwnd = hwnd;
            SetPropW(hwnd, VIEW_PROP, v);
            break;

        case WM_SIZE:
            TrackSize(v, wParam, lParam);
            break;

        case WM_SIZING:
            LimitDrag(v, wParam, reinterpret_cast<RECT*>(lParam));
            break;

        case WM_ENTERSIZEMOVE:
            v->isDragging = true;
            break;

        case WM_EXITSIZEMOVE:
            v->isDragging = false;
            ApplyGrid(v);
            break;

        case WM_TIMER:
            if (wParam == RESTORE_TIMER) {
                KillTimer(hwnd, RESTORE_TIMER);
                v->isRestored = true;
                ApplyGrid(v);
                return true;
            }

            break;

        case WM_NCDESTROY:
            RemovePropW(hwnd, VIEW_PROP);

            if (!v->isCreating) {
                std::free(v);
            }

            break;
    }

    return message && message(hwnd, msg, wParam, lParam, result, messageUser);
}

} // End Global Namespace


/// EZ: Splitting
// todo: maybe support for more splitting types, like a diagonal split maybe
HWND CreateBasicSplittableWindow(const Options& options, const SplitOptions& split) {
    SplitView* v = static_cast<SplitView*>(std::calloc(1, sizeof(SplitView)));
    if (!v) {
        return nullptr;
    }

    v->paint = options.paint;
    v->overlay = options.overlay;
    v->message = options.message;
    v->user = options.user;
    v->grid = { std::max(1, split.columns), std::max(1, split.rows), {} };
    v->awaitedGrid = v->grid;
    v->splitTitleBar = split.splitTitleBar;
    v->isCreating = true;
    v->isRestored = true;

    Options wrapped = options;
    wrapped.paint = PaintSplit;
    wrapped.overlay = PaintSplitOverlay;
    wrapped.message = OnSplitMessage;
    wrapped.user = v;

    HWND hwnd = CreateWPPWindow(wrapped);
    if (!hwnd) {
        std::free(v);
        return nullptr;
    }

    v->isCreating = false;
    SetClosedSize(v, GetWindowSize(hwnd));
    ApplyGrid(v);

    return hwnd;
}

void SetSplitGrid(HWND hwnd, int columns, int rows) {
    SplitView* v = GetView(hwnd);
    if (!v) {
        return;
    }

    v->awaitedGrid.columns = std::max(1, columns);
    v->awaitedGrid.rows = std::max(1, rows);
    ApplyGrid(v);
}

void SetSplitGap(HWND hwnd, int x, int y) {
    if (SplitView* v = GetView(hwnd)) {
        v->awaitedGrid.gap = { std::max(0, x), std::max(0, y) };
        ApplyGrid(v);
    }
}

/// EZ: Parts
RECT GetPartRect(HWND hwnd, int column, int row) {
    const SplitView* v = GetView(hwnd);
    if (!v || column < 0 || column >= v->grid.columns || row < 0 || row >= v->grid.rows) {
        return {};
    }

    Axis x;
    Axis y;
    GetBodyAxes(v, &x, &y);

    int left = PartStart(x, column);
    int top = GetBodyRect(hwnd).top + PartStart(y, row);

    return { left, top, left + PartLength(x, column), top + PartLength(y, row) };
}

bool GetContentPoint(HWND hwnd, POINT* point) {
    const SplitView* v = GetView(hwnd);
    if (!v) {
        return false;
    }

    Axis x;
    Axis y;
    GetBodyAxes(v, &x, &y);

    POINT content = { point->x, point->y - GetBodyRect(hwnd).top };
    if (!RemoveGaps(x, &content.x) || !RemoveGaps(y, &content.y)) {
        return false;
    }

    *point = content;
    return true;
}

} // End WPP::EZ Namespace
