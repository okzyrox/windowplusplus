// Splitting Example 

#include "windowplusplus.h"

const UINT_PTR SPLIT_ANIM_TIMER = 1;
struct SplitData {
    int gap;
    bool vertical;
};

/// Utils

void CutGap(const wpp::Canvas& canvas, const SplitData& split) {
    RECT gap = { 
        0, 
        0, 
        canvas.width, 
        canvas.height 
    };
    int half = split.gap / 2;

    if (split.vertical) {
        gap.left = canvas.width / 2 - half;
        gap.right = canvas.width / 2 + half;
    } else {
        gap.top = canvas.height / 2 - half;
        gap.bottom = canvas.height / 2 + half;
    }

    wpp::CutRect(canvas, gap);
}

/// Window

void Animate(HWND hwnd, SplitData& split) {
    RECT body = wpp::GetBodyRect(hwnd);
    int size = split.vertical ? body.right - body.left : body.bottom - body.top;
    int maxGap = size - 2;

    if (maxGap > 0) {
        split.gap = (split.gap + wpp::Scale(hwnd, 2)) % maxGap;
    }

    wpp::Redraw(hwnd);
}

void PaintBody(HWND, const wpp::Canvas& canvas, void* user) {
    int dpi = int(canvas.dpi);

    for (int y = 0; y < canvas.height; ++y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        uint32_t g = uint8_t(100 + y * 96 / dpi / 5);

        for (int x = 0; x < canvas.width; ++x) {
            uint32_t r = y == 0 ? uint32_t(uint8_t(40 + x * 96 / dpi / 5)) << 16 : canvas.pixels[x] & 0xFF0000;
            row[x] = 0xFF000000 | r | (g << 8) | 220;
        }
    }

    CutGap(canvas, *static_cast<SplitData*>(user));
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    SplitData& split = *static_cast<SplitData*>(user);

    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, SPLIT_ANIM_TIMER, 16, nullptr);
            break;

        case WM_TIMER:
            if (wParam == SPLIT_ANIM_TIMER) {
                Animate(hwnd, split);
                return true;
            }

            break;

        case WM_LBUTTONDOWN:
            if (HIWORD(lParam) >= wpp::GetBodyRect(hwnd).top) {
                split.vertical = !split.vertical;
                split.gap = 0;
            }

            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            break;
    }

    // Instruct lib to handle everything else :)
    return false;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int nCmdShow) {
    wpp::EnableDPIAwareness();
    SplitData split = {};
    
    wpp::Options options;
    options.title = L"Splitting Example";
    options.topmost = true;
    options.palette.titleBar = RGB(20, 60, 40);
    options.palette.text = RGB(255, 210, 90);
    options.paint = PaintBody;
    options.message = OnMessage;
    options.user = &split;

    HWND hwnd = wpp::CreateWPPWindow(options);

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
