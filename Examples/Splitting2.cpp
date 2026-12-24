// Spliting Example using the easy-er API
// Window can be further split with SPACE & SHIFT or reset with R.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_ez.h"

#include <windowsx.h>
#include <algorithm>
#include <cmath>

const UINT_PTR SPLIT_ANIM_TIMER = 1;
const float SPLIT_ANIM_DUR = 6; // Secs
const int GAP_SIZE = 60;
const int MAX_SPLITS = 8;

struct SplitData {
    POINT circle;
    int splits;
    float splitDur;
    DWORD lastTick;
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
            data.lastTick = GetTickCount();
            SetTimer(hwnd, SPLIT_ANIM_TIMER, 16, nullptr);
            break;

        case WM_TIMER:
            if (wParam == SPLIT_ANIM_TIMER) {
                DWORD now = GetTickCount();
                float elapsed = (now - data.lastTick) * 0.001f;
                data.lastTick = now;

                if (!IsZoomed(hwnd) && !IsIconic(hwnd) && !wpp::IsAnimating(hwnd)) {
                    data.splitDur = std::fmod(data.splitDur + elapsed, SPLIT_ANIM_DUR); // Extended to stop some jumpy stuff
                }

                float open = 0.5f - 0.5f * std::cos(data.splitDur / SPLIT_ANIM_DUR * 6.2831853f);
                int gap = int(wpp::Scale(hwnd, GAP_SIZE) * open);

                wpp::ez::SetSplitGap(hwnd, gap, gap);
                return true;
            }

            break;

        case WM_LBUTTONDOWN:
            wpp::ez::DragPart(hwnd, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
            break;

        case WM_RBUTTONDOWN: {
            POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (wpp::ez::GetContentPoint(hwnd, &point)) {
                data.circle = point;
            }

            break;
        }

        case WM_KEYDOWN: {
            if (wParam == 'R') {
                wpp::ez::ResetParts(hwnd);
                break;
            }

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
    SplitData data = { { 400, 300 }, 3, 0, 0 };

    wpp::Options options;
    options.title = L"Splitting 2 Example!";
    options.topmost = true;
    options.paint = PaintBody;
    options.message = OnMessage;
    options.maximizeButton = false;

    // Theme!
    options.palette.titleBar = RGB(122, 14, 38);
    options.palette.inactiveTitleBar = RGB(66, 14, 26);
    options.palette.text = RGB(255, 226, 230);
    options.palette.inactiveText = RGB(176, 124, 134);
    options.palette.border = RGB(168, 28, 58);
    options.palette.buttonHover = RGB(156, 26, 54);
    options.palette.buttonPressed = RGB(88, 8, 26);
    options.palette.closeHover = RGB(226, 38, 66);
    options.palette.closePressed = RGB(176, 20, 46);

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
