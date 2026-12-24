#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_ez.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

namespace wpp::ez { // Begin WPP::EZ Namespace
namespace { // Begin Global Namespace

const wchar_t* VIEW_PROP = L"WPPSplitView";
constexpr UINT_PTR PART_ANIM_TIMER = 0x455A5054;

/// Scaled by DPI
/// Always empty
constexpr int ICON_BLANK_WIDTH = 2; // Between the icon and the title
constexpr int BUTTONS_BLANK_WIDTH = 4; // Between the title and the buttons

struct Motion {
    bool isMoving;
    bool isResizing;
    double elapsed;
    double duration;
    Easing easing;
    POINT from;
    POINT to;
    SIZE fromSize;
    SIZE toSize;
};

struct Part {
    POINT offset;
    SIZE size; // size in grid
    Motion motion;
    int order; // Z Order (highter to lower)
};

struct Grid {
    int columns;
    int rows;
    SIZE gap;
    Part* parts;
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
    TitlePosition titlePosition;
    int topOrder;
    LONGLONG lastTick; // Of the animations

    bool isCreating;
    bool isDraggingWindow;
    bool hasPieceWindows;

    // Part being dragged by the mouse
    bool isDraggingPart;
    int dragColumn;
    int dragRow;
    POINT dragCursor;
    POINT dragStart; // Where the part once was
};

/// Layout

Part* GetPart(const Grid& grid, int column, int row) {
    if (column < 0 || column >= grid.columns || row < 0 || row >= grid.rows) {
        return nullptr;
    }

    return &grid.parts[row * grid.columns + column];
}

POINT PartPosition(const Grid& grid, int column, int row) {
    POINT offset = GetPart(grid, column, row)->offset;
    return { offset.x + grid.gap.cx * column, offset.y + grid.gap.cy * row };
}

RECT PartRect(const SplitView* v, const Grid& grid, int column, int row) {
    RECT body = GetBodyRect(v->hwnd);
    int width = body.right - body.left;
    int height = body.bottom - body.top;

    return {
        MulDiv(width, column, grid.columns),
        body.top + MulDiv(height, row, grid.rows),
        MulDiv(width, column + 1, grid.columns),
        body.top + MulDiv(height, row + 1, grid.rows)
    };
}

RECT PartRect(const SplitView* v, int column, int row) {
    return PartRect(v, v->grid, column, row);
}

bool CopyGrid(Grid* to, const Grid& from) {
    int count = from.columns * from.rows;
    auto* parts = static_cast<Part*>(std::realloc(to->parts, count * sizeof(Part)));
    if (!parts) {
        return false;
    }

    std::copy_n(from.parts, count, parts);
    *to = from;
    to->parts = parts;
    return true;
}

bool ResizeGrid(Grid* grid, int columns, int rows) {
    auto* parts = static_cast<Part*>(std::calloc(size_t(columns) * rows, sizeof(Part)));
    if (!parts) {
        return false;
    }

    std::free(grid->parts);
    grid->columns = columns;
    grid->rows = rows;
    grid->parts = parts;
    return true;
}

/// Pieces

struct PieceList {
    Piece* pieces;
    int count;
};

void AddPiece(PieceList* list, RECT source, POINT offset, bool attached = false) {
    if (source.right > source.left && source.bottom > source.top) {
        Piece piece = {};
        piece.source = source;
        piece.offset = offset;
        piece.attached = attached;
        list->pieces[list->count++] = piece;
    }
}

void AddPartPiece(const SplitView* v, PieceList* list, int column, int row, const RECT& source, bool attached) {
    POINT offset = PartPosition(v->grid, column, row);
    SIZE size = GetPart(v->grid, column, row)->size;
    if (size.cx <= 0 || size.cy <= 0) {
        AddPiece(list, source, offset, attached);
        return;
    }

    RECT part = PartRect(v, column, row);
    int width = std::max(1L, part.right - part.left);
    int height = std::max(1L, part.bottom - part.top);

    RECT to = {
        part.left + MulDiv(source.left - part.left, size.cx, width),
        part.top + MulDiv(source.top - part.top, size.cy, height),
        part.left + MulDiv(source.right - part.left, size.cx, width),
        part.top + MulDiv(source.bottom - part.top, size.cy, height)
    };

    int count = list->count;
    AddPiece(list, source, { offset.x + to.left - source.left, offset.y + to.top - source.top }, attached);
    if (list->count > count) {
        list->pieces[count].size = { std::max(1L, to.right - to.left), std::max(1L, to.bottom - to.top) };
    }
}

RECT TitleRect(const SplitView* v, int column) {
    RECT rect = PartRect(v, column, 0);
    LONG buttons = std::max(0L, GetButtonsRect(v->hwnd).left);

    rect.bottom = rect.top;
    rect.top = 0;

    if (column == v->grid.columns - 1) {
        rect.left = std::min(rect.left, buttons);
    } else {
        rect.right = std::min(rect.right, buttons);
    }

    return rect;
}

void AddWholeTitleBar(const SplitView* v, PieceList* list) {
    RECT bar = GetBodyRect(v->hwnd);
    bar.bottom = bar.top;
    bar.top = 0;

    LONG titleLeft = std::max(1L, GetTitleRect(v->hwnd).left);
    LONG titleRight = std::max(titleLeft, GetButtonsRect(v->hwnd).left);
    LONG gaps = v->grid.gap.cx * (v->grid.columns - 1);
    LONG titleOffset = v->titlePosition == TitlePosition::Center ? gaps / 2 : 0;

    auto addSlice = [&](LONG left, LONG right, LONG offset) {
        AddPiece(list, { left, bar.top, right, bar.bottom }, { offset, 0 }, list->count > 0);
    };

    // Blanks between the gaps of the titlebar
    // Looks.... cursed but i think its funny
    auto fillGap = [&](LONG right, int width, LONG from, LONG to) {
        LONG step = std::max(1, Scale(v->hwnd, width));
        for (LONG x = from; x < to; x += step) {
            addSlice(std::max(0L, right - step), right, std::min(x + step, to));
        }
    };

    addSlice(0, titleLeft, 0);
    fillGap(titleLeft, ICON_BLANK_WIDTH, 0, titleOffset);
    addSlice(titleLeft, titleRight, titleOffset);
    fillGap(titleRight, BUTTONS_BLANK_WIDTH, titleOffset, gaps);
    addSlice(titleRight, bar.right, gaps);
}

bool IsSplit(const Grid& grid) {
    if (grid.gap.cx * (grid.columns - 1) != 0 || grid.gap.cy * (grid.rows - 1) != 0) {
        return true;
    }

    return std::any_of(grid.parts, grid.parts + grid.columns * grid.rows, [](const Part& part) {
        return part.offset.x != 0 || part.offset.y != 0 || part.size.cx != 0 || part.size.cy != 0;
    });
}

void UpdatePieces(const SplitView* v) {
    const Grid& grid = v->grid;
    if (!IsSplit(grid)) {
        SetPieces(v->hwnd, nullptr, 0);
        return;
    }

    int count = grid.columns * grid.rows;
    int fillers = grid.gap.cx * (grid.columns - 1) + 3;
    auto* pieces = static_cast<Piece*>(std::malloc((count + grid.columns + fillers) * sizeof(Piece)));
    auto* order = static_cast<int*>(std::malloc(count * sizeof(int)));
    PieceList list = { pieces, 0 };

    if (pieces && order) {
        for (int i = 0; i < count; ++i) {
            order[i] = i;
        }

        std::sort(order, order + count, [&](int a, int b) {
            int orderA = grid.parts[a].order;
            int orderB = grid.parts[b].order;
            return orderA != orderB ? orderA < orderB : a < b;
        });

        if (!v->splitTitleBar) {
            AddWholeTitleBar(v, &list);
        }

        for (int i = 0; i < count; ++i) {
            int column = order[i] % grid.columns;
            int row = order[i] / grid.columns;

            AddPartPiece(v, &list, column, row, PartRect(v, column, row), false);
            if (row == 0 && v->splitTitleBar) {
                AddPartPiece(v, &list, column, row, TitleRect(v, column), true);
            }
        }

        SetPieces(v->hwnd, pieces, list.count);
    }

    std::free(order);
    std::free(pieces);
}

/// Window Logic

SplitView* GetView(HWND hwnd) {
    return static_cast<SplitView*>(GetPropW(hwnd, VIEW_PROP));
}

void FollowCursor(SplitView* v) { // Utility for dragging.
    Part* part = GetPart(v->awaitedGrid, v->dragColumn, v->dragRow);
    if (!v->isDraggingPart || !part) {
        return;
    }

    POINT cursor;
    GetCursorPos(&cursor);

    part->offset = {
        v->dragStart.x + cursor.x - v->dragCursor.x - v->awaitedGrid.gap.cx * v->dragColumn,
        v->dragStart.y + cursor.y - v->dragCursor.y - v->awaitedGrid.gap.cy * v->dragRow
    };
}

void ApplyGrid(SplitView* v) {
    FollowCursor(v);

    if (!v->isCreating && !v->isDraggingWindow && CopyGrid(&v->grid, v->awaitedGrid)) { // cheaty opt
        UpdatePieces(v);
    }

    Redraw(v->hwnd);
}

/// Animations

double Ease(Easing easing, double t) {
    if (t >= 1) {
        return 1;
    }

    double left = 1 - t;
    switch (easing) {
        /// Source: https://easings.net
        case Easing::Linear:
            return t;
        case Easing::In:
            return t * t * t;
        case Easing::Out:
            return 1 - left * left * left;
        case Easing::InOut:
            return t < 0.5 ? 4 * t * t * t : 1 - 4 * left * left * left;
        case Easing::Overshoot:
            return 1 - left * left * (2.7 * left - 1.7);
        case Easing::Elastic:
            return 1 - std::pow(2, -10 * t) * std::cos(t * 20.943951);
        case Easing::Bounce: {
            const double starts[] = { 1.5, 2.25, 2.625 };
            const double floors[] = { 0.75, 0.9375, 0.984375 };
            double x = t * 2.75;
            if (x < 1) {
                return x * x;
            }

            int i = x < 2 ? 0 : x < 2.5 ? 1 : 2;
            return (x - starts[i]) * (x - starts[i]) + floors[i];
        }
    }

    return t;
}

LONG EaseBetween(LONG from, LONG to, double amount) {
    return LONG(std::lround(from + (to - from) * amount));
}

SIZE GridSize(const SplitView* v, int column, int row) {
    RECT r = PartRect(v, v->awaitedGrid, column, row);
    return { r.right - r.left, r.bottom - r.top };
}

bool IsInMotion(const Part& part) {
    return part.motion.isMoving || part.motion.isResizing;
}

void AdvancePart(SplitView* v, int column, int row, double seconds) {
    Part* part = GetPart(v->awaitedGrid, column, row);
    Motion& motion = part->motion;
    motion.elapsed += seconds;

    bool isDone = motion.elapsed >= motion.duration;
    double amount = isDone ? 1 : Ease(motion.easing, motion.elapsed / motion.duration);

    if (motion.isMoving) {
        part->offset = {
            EaseBetween(motion.from.x, motion.to.x, amount),
            EaseBetween(motion.from.y, motion.to.y, amount)
        };
    }

    if (motion.isResizing) {
        part->size = {
            std::max(1L, EaseBetween(motion.fromSize.cx, motion.toSize.cx, amount)),
            std::max(1L, EaseBetween(motion.fromSize.cy, motion.toSize.cy, amount))
        };

        SIZE normal = GridSize(v, column, row);
        if (isDone && part->size.cx == normal.cx && part->size.cy == normal.cy) {
            part->size = {};
        }
    }

    if (isDone) {
        motion = {};
    }
}

LONGLONG GetTick() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

void AdvanceAnimations(SplitView* v) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    LONGLONG now = GetTick();
    double seconds = double(now - v->lastTick) / frequency.QuadPart;
    v->lastTick = now;

    // Waits until parts are visible somewhere
    if (IsAnimating(v->hwnd) || IsIconic(v->hwnd) || IsZoomed(v->hwnd)) {
        return;
    }

    const Grid& grid = v->awaitedGrid;
    bool hasMoved = false;
    bool isActive = false;

    for (int i = 0; i < grid.columns * grid.rows; ++i) {
        if (IsInMotion(grid.parts[i])) {
            AdvancePart(v, i % grid.columns, i / grid.columns, seconds);
            hasMoved = true;
            isActive = isActive || IsInMotion(grid.parts[i]);
        }
    }

    if (!isActive) {
        KillTimer(v->hwnd, PART_ANIM_TIMER);
        v->lastTick = 0;
    }
    if (hasMoved) {
        ApplyGrid(v);
    }
}

void StopDraggingPart(SplitView* v) {
    if (v->isDraggingPart) {
        v->isDraggingPart = false;
        ReleaseCapture();
    }
}

void FreeView(SplitView* v) {
    std::free(v->grid.parts);
    std::free(v->awaitedGrid.parts);
    std::free(v);
}

void OnSplitPaint(HWND hwnd, const Canvas& canvas, void* user) {
    // Swap as view through userdata
    // although directly casting is probably bad, so maybe a seperate struct ptr might be better at some point
    const SplitView* v = static_cast<SplitView*>(user);
    v->paint(hwnd, canvas, v->user);
}

void OnSplitOverlay(HWND hwnd, const Canvas& canvas, void* user) {
    const SplitView* v = static_cast<SplitView*>(user);
    v->overlay(hwnd, canvas, v->user);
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
            if (wParam != SIZE_MINIMIZED) {
                UpdatePieces(v);
            }

            break;

        case WM_ENTERSIZEMOVE:
            v->isDraggingWindow = !v->hasPieceWindows; // No clip
            break;

        case WM_EXITSIZEMOVE:
            v->isDraggingWindow = false;
            if (CopyGrid(&v->grid, v->awaitedGrid)) {
                UpdatePieces(v);
            }

            break;

        case WM_TIMER:
            if (wParam == PART_ANIM_TIMER) {
                AdvanceAnimations(v);
                return true;
            }

            break;

        case WM_MOUSEMOVE:
            if (v->isDraggingPart) {
                ApplyGrid(v);
            }

            break;

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            StopDraggingPart(v);
            break;

        case WM_CAPTURECHANGED:
            v->isDraggingPart = false;
            break;

        case WM_NCDESTROY:
            RemovePropW(hwnd, VIEW_PROP);

            if (!v->isCreating) {
                FreeView(v);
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
    v->splitTitleBar = split.splitTitleBar;
    v->titlePosition = options.titlePosition;
    v->hasPieceWindows = options.pieceWindows;
    v->isCreating = true;

    int columns = std::max(1, split.columns);
    int rows = std::max(1, split.rows);
    if (!ResizeGrid(&v->awaitedGrid, columns, rows) || !CopyGrid(&v->grid, v->awaitedGrid)) {
        FreeView(v);
        return nullptr;
    }

    Options wrapped = options;
    wrapped.paint = options.paint ? OnSplitPaint : nullptr;
    wrapped.overlay = options.overlay ? OnSplitOverlay : nullptr;
    wrapped.message = OnSplitMessage;
    wrapped.user = v;

    HWND hwnd = CreateWPPWindow(wrapped);
    if (!hwnd) {
        FreeView(v);
        return nullptr;
    }

    v->isCreating = false;
    ApplyGrid(v);

    return hwnd;
}

void SetSplitGrid(HWND hwnd, int columns, int rows) {
    SplitView* v = GetView(hwnd);
    if (!v) {
        return;
    }

    columns = std::max(1, columns);
    rows = std::max(1, rows);

    if (columns != v->awaitedGrid.columns || rows != v->awaitedGrid.rows) {
        StopDraggingPart(v);
        ResizeGrid(&v->awaitedGrid, columns, rows);
        ApplyGrid(v);
    }
}

void SetSplitGap(HWND hwnd, int x, int y) {
    if (SplitView* v = GetView(hwnd)) {
        v->awaitedGrid.gap = { std::max(0, x), std::max(0, y) };
        ApplyGrid(v);
    }
}

/// EZ: Parts
void MovePart(HWND hwnd, int column, int row, int x, int y) {
    SplitView* v = GetView(hwnd);
    Part* part = v ? GetPart(v->awaitedGrid, column, row) : nullptr;

    if (part) {
        part->offset = { x, y };
        part->motion.isMoving = false;
        ApplyGrid(v);
    }
}

void AnimatePart(HWND hwnd, int column, int row, const PartAnimation& animation) {
    SplitView* v = GetView(hwnd);
    Part* part = v ? GetPart(v->awaitedGrid, column, row) : nullptr;
    if (!part) {
        return;
    }

    SIZE size = part->size.cx > 0 ? part->size : GridSize(v, column, row);
    SIZE target = {
        animation.targetSize.cx > 0 ? animation.targetSize.cx : size.cx,
        animation.targetSize.cy > 0 ? animation.targetSize.cy : size.cy
    };

    Motion motion = {};
    motion.isMoving = true;
    motion.isResizing = target.cx != size.cx || target.cy != size.cy;
    motion.duration = animation.duration;
    motion.easing = animation.easing;
    motion.from = part->offset;
    motion.to = animation.target;
    motion.fromSize = size;
    motion.toSize = target;
    part->motion = motion;

    if (v->isDraggingPart && v->dragColumn == column && v->dragRow == row) {
        StopDraggingPart(v);
    }

    if (!(animation.duration > 0)) {
        AdvancePart(v, column, row, 0);
        ApplyGrid(v);
    } else if (!v->lastTick) {
        v->lastTick = GetTick();
        SetTimer(hwnd, PART_ANIM_TIMER, USER_TIMER_MINIMUM, nullptr);
    }
}

bool IsPartAnimating(HWND hwnd, int column, int row) {
    SplitView* v = GetView(hwnd);
    Part* part = v ? GetPart(v->awaitedGrid, column, row) : nullptr;
    return part && IsInMotion(*part);
}

POINT GetPartOffset(HWND hwnd, int column, int row) {
    SplitView* v = GetView(hwnd);
    Part* part = v ? GetPart(v->awaitedGrid, column, row) : nullptr;
    return part ? part->offset : POINT{};
}

void ResetParts(HWND hwnd) {
    if (SplitView* v = GetView(hwnd)) {
        StopDraggingPart(v);
        std::fill_n(v->awaitedGrid.parts, v->awaitedGrid.columns * v->awaitedGrid.rows, Part{});
        v->topOrder = 0;
        ApplyGrid(v);
    }
}

bool DragPart(HWND hwnd, POINT point) {
    SplitView* v = GetView(hwnd);
    int column = 0;
    int row = 0;

    if (!v || IsZoomed(hwnd) || !GetPartAt(hwnd, point, &column, &row)) {
        return false;
    }

    Part* part = GetPart(v->awaitedGrid, column, row);
    part->order = ++v->topOrder;
    part->motion.isMoving = false; // Mouse available 
    v->dragColumn = column;
    v->dragRow = row;
    v->dragStart = PartPosition(v->awaitedGrid, column, row);
    GetCursorPos(&v->dragCursor);

    SetCapture(hwnd);
    v->isDraggingPart = true;
    ApplyGrid(v);
    return true;
}

bool GetPartAt(HWND hwnd, POINT point, int* column, int* row) {
    const SplitView* v = GetView(hwnd);
    if (!v) {
        return false;
    }

    for (int i = 0; i < v->grid.columns * v->grid.rows; ++i) {
        RECT rect = PartRect(v, i % v->grid.columns, i / v->grid.columns);

        if (PtInRect(&rect, point)) {
            *column = i % v->grid.columns;
            *row = i / v->grid.columns;
            return true;
        }
    }

    return false;
}

RECT GetPartRect(HWND hwnd, int column, int row) {
    const SplitView* v = GetView(hwnd);
    return v && GetPart(v->grid, column, row) ? PartRect(v, column, row) : RECT{};
}

bool GetContentPoint(HWND hwnd, POINT* point) {
    RECT body = GetBodyRect(hwnd);
    if (!PtInRect(&body, *point)) {
        return false;
    }

    point->y -= body.top;
    return true;
}

} // End WPP::EZ Namespace
