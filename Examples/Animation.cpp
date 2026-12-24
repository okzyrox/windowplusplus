// Part Animations Example using the easy API
// also uses pieced windows

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_ez.h"
#include "windowplusplus_text.h"

#include <windowsx.h>
#include <algorithm>
#include <cstdlib>

/// Constants
const int COLUMNS = 3;
const int ROWS = 2;
const int PART_COUNT = COLUMNS * ROWS;

const float ANIM_DUR = 0.7f;
const float GRAB_DUR = 0.2f;
const int SPREAD_SIZE = 50;

struct EasingInfo {
    wpp::ez::Easing easing;
    const wchar_t* name;
};

const EasingInfo EASINGS_LIST[] = {
    { wpp::ez::Easing::Overshoot, L"Overshoot" },
    { wpp::ez::Easing::Elastic, L"Elastic" },
    { wpp::ez::Easing::Bounce, L"Bounce" },
    { wpp::ez::Easing::Linear, L"Linear" },
    { wpp::ez::Easing::In, L"In" },
    { wpp::ez::Easing::Out, L"Out" },
    { wpp::ez::Easing::InOut, L"In Out" }
};
const int EASING_COUNT = sizeof(EASINGS_LIST) / sizeof(EASINGS_LIST[0]);

const COLORREF PART_COLORS[PART_COUNT] = {
    RGB(214, 69, 80), RGB(224, 122, 60), RGB(222, 170, 60),
    RGB(70, 160, 110), RGB(62, 130, 200), RGB(130, 90, 200)
};

struct AnimationData {
    int columns[PART_COUNT];
    int easing;
    bool isSpread;
    int heldPart;
};

/// Animating

SIZE GetPartSize(HWND hwnd, int part) {
    RECT rect = wpp::ez::GetPartRect(hwnd, part % COLUMNS, part / COLUMNS);
    return { rect.right - rect.left, rect.bottom - rect.top };
}

void ReturnPart(HWND hwnd, const AnimationData& data, int part) {
    int column = part % COLUMNS;
    int row = part / COLUMNS;
    RECT from = wpp::ez::GetPartRect(hwnd, column, row);
    RECT to = wpp::ez::GetPartRect(hwnd, data.columns[part], row);
    int spread = data.isSpread ? wpp::Scale(hwnd, SPREAD_SIZE) : 0;

    // messy tweend return
    wpp::ez::PartAnimation animation;
    animation.duration = ANIM_DUR;
    animation.easing = EASINGS_LIST[data.easing].easing;
    animation.targetSize = GetPartSize(hwnd, part);
    animation.target = {
        to.left - from.left + (data.columns[part] * 2 - (COLUMNS - 1)) * spread / 2,
        (row * 2 - (ROWS - 1)) * spread / 2
    };

    wpp::ez::AnimatePart(hwnd, column, row, animation);
}

void DoReset(HWND hwnd, const AnimationData& data) {
    for (int i = 0; i < PART_COUNT; ++i) {
        if (i != data.heldPart) {
            ReturnPart(hwnd, data, i);
        }
    }
}

void DoShuffle(AnimationData& data) {
    for (int row = 0; row < ROWS; ++row) {
        int* columns = data.columns + row * COLUMNS;
        std::rotate(columns, columns + 1 + std::rand() % (COLUMNS - 1), columns + COLUMNS);

        if (std::rand() % 2) {
            std::swap(columns[0], columns[1]);
        }
    }
}

void GrabPart(HWND hwnd, AnimationData& data, POINT point) {
    int column = 0;
    int row = 0;
    if (!wpp::ez::GetPartAt(hwnd, point, &column, &row)) {
        return;
    }

    SIZE size = GetPartSize(hwnd, row * COLUMNS + column);
    wpp::ez::PartAnimation animation;
    animation.duration = GRAB_DUR;
    animation.target = wpp::ez::GetPartOffset(hwnd, column, row);
    animation.targetSize = { size.cx * 6 / 5, size.cy * 6 / 5 };
    
    wpp::ez::AnimatePart(hwnd, column, row, animation);
    if (wpp::ez::DragPart(hwnd, point)) {
        data.heldPart = row * COLUMNS + column;
    }
}

/// Window

void FillArea(const wpp::Canvas& canvas, const RECT& rect, COLORREF color) {
    uint32_t pixel = 0xFF000000 | GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color);
    for (int y = rect.top; y < rect.bottom; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        std::fill(row + rect.left, row + rect.right, pixel);
    }
}

void PaintBody(HWND hwnd, const wpp::Canvas& canvas, void* user) {
    const AnimationData& data = *static_cast<AnimationData*>(user);
    int top = wpp::GetBodyRect(hwnd).top;
    for (int i = 0; i < PART_COUNT; ++i) {
        RECT rect = wpp::ez::GetPartRect(hwnd, i % COLUMNS, i / COLUMNS);
        OffsetRect(&rect, 0, -top);
        FillArea(canvas, rect, PART_COLORS[i]);

        if (i == 4) { // Easing type name
            wpp::text::TextStyle style;
            style.align = wpp::text::Align::Center;
            style.verticalAlign = wpp::text::VerticalAlign::Center;
            style.size = 26;
            style.weight = FW_SEMIBOLD;
            wpp::text::DrawLabel(canvas, EASINGS_LIST[data.easing].name, rect, style);
        }
    }
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    AnimationData& data = *static_cast<AnimationData*>(user);

    switch (msg) {
        case WM_LBUTTONDOWN:
            GrabPart(hwnd, data, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
            break;

        case WM_CAPTURECHANGED: // Let go
            if (data.heldPart >= 0) {
                int part = data.heldPart;
                data.heldPart = -1;
                ReturnPart(hwnd, data, part);
            }

            break;

        case WM_KEYDOWN: {
            bool isHeld = lParam & (1 << 30);
            if (isHeld) {
                break;
            }

            if (wParam == VK_SPACE) {
                data.isSpread = !data.isSpread;
                DoReset(hwnd, data);
            } else if (wParam == 'S') {
                DoShuffle(data);
                DoReset(hwnd, data);
            } else if (wParam == VK_LEFT || wParam == VK_RIGHT) {
                int step = wParam == VK_RIGHT ? 1 : EASING_COUNT - 1;
                data.easing = (data.easing + step) % EASING_COUNT;
                wpp::Redraw(hwnd);
            } else if (wParam == VK_ESCAPE) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }

            break;
        }

        case WM_DESTROY:
            PostQuitMessage(0);
            break;
    }

    return false;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int nCmdShow) {
    wpp::EnableDPIAwareness();
    std::srand(GetTickCount());

    AnimationData anim = { { 0, 1, 2, 0, 1, 2 }, 0, false, -1 };

    wpp::Options options;
    options.title = L"Animation Example";
    options.resizable = false;
    options.pieceWindows = true;
    options.paint = PaintBody;
    options.message = OnMessage;
    options.user = &anim;

    wpp::ez::SplitOptions split;
    split.columns = COLUMNS;
    split.rows = ROWS;

    HWND hwnd = wpp::ez::CreateBasicSplittableWindow(options, split);
    if (!hwnd) {
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return 0;
}
