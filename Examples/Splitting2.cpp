// Spliting Example using the easy-er API
// Window can be further split with SPACE & SHIFT.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_ez.h"

#include <algorithm>
#include <cmath>

const UINT_PTR SPLIT_ANIM_TIMER = 1;
const float SPLIT_ANIM_DUR = 6; // Secs
const int GAP_SIZE = 60;
const int MAX_SPLITS = 8;

struct SplitData {
    POINT circle;
    int splits;
};

/// Utils

// Alternates between adding a column and row
int GetColumns(int splits) {
    return 1 + (splits + 1) / 2;
}

int GetRows(int splits) {
    return 1 + splits / 2;
}

/// Window

void PaintBody(HWND hwnd, const wpp::Canvas& canvas, void* user) {
    POINT circle = static_cast<SplitData*>(user)->circle;
    int radius = wpp::Scale(hwnd, 60);

    for (int y = 0; y < canvas.height; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        uint32_t green = 60 + 140 * y / canvas.height;

        for (int x = 0; x < canvas.width; ++x) {
            uint32_t red = 40 + 180 * x / canvas.width;
            row[x] = 0xFF000000 | (red << 16) | (green << 8) | 220;
        }
    }

    wpp::CutEllipse(canvas, {
        circle.x - radius,
        circle.y - radius,
        circle.x + radius,
        circle.y + radius
    });
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    SplitData& data = *static_cast<SplitData*>(user);

    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, SPLIT_ANIM_TIMER, 16, nullptr);
            break;

        case WM_TIMER:
            if (wParam == SPLIT_ANIM_TIMER) {
                float time = std::fmod(GetTickCount() * 0.001f, SPLIT_ANIM_DUR) / SPLIT_ANIM_DUR;
                float open = 0.5f - 0.5f * std::cos(time * 6.2831853f);
                int gap = int(wpp::Scale(hwnd, GAP_SIZE) * open);

                wpp::ez::SetSplitGap(hwnd, gap, gap);
                return true;
            }

            break;

        case WM_LBUTTONDOWN: {
            POINT point = { LOWORD(lParam), HIWORD(lParam) };
            if (wpp::ez::GetContentPoint(hwnd, &point)) {
                data.circle = point;
            }

            break;
        }

        case WM_KEYDOWN: {
            bool isHeld = lParam & (1 << 30);
            if (isHeld || (wParam != VK_SPACE && wParam != VK_SHIFT)) {
                break;
            }

            int splits = data.splits + (wParam == VK_SPACE ? 1 : -1);
            data.splits = std::max(0, std::min(splits, MAX_SPLITS));

            wpp::ez::SetSplitGrid(hwnd, GetColumns(data.splits), GetRows(data.splits));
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
    SplitData data = { { 400, 300 }, 3 };

    wpp::Options options;
    options.title = L"Spliting 2 Example!";
    options.topmost = true;
    options.paint = PaintBody;
    options.message = OnMessage;
    options.user = &data;

    wpp::ez::SplitOptions split;
    split.columns = GetColumns(data.splits);
    split.rows = GetRows(data.splits);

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
