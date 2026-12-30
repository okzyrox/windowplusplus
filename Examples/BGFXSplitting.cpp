// bgfx Splitting Example
// Identical to OpenGL Splitting Example

#include "windowplusplus_bgfx.h"

#include <cmath>
#include <cstring>
#include <initializer_list>

#define BGFX_PLATFORM_SUPPORTS_ESSL 0
#define BGFX_PLATFORM_SUPPORTS_WGSL 0
#include <bgfx/embedded_shader.h>
#include "shaders/cube.h" // Compiled for other renderers.

const UINT_PTR SPLIT_ANIM_TIMER = 1;
const float SPLIT_ANIM_DUR = 6; // Secs
const int GAP_SIZE = 160;
const int MIN_HEIGHT = 80;

/// Scene

struct SceneData {
    // Render
    wpp::gfx::BGFXSurface* surface;
    bgfx::ProgramHandle program;
    bgfx::UniformHandle sceneUniform;
    DWORD startTime;
    bool isBackgroundShow;

    // Paint
    int gap;
    int closedHeight; // Of the window, without the gap.
    float splitDur;
    DWORD lastTick;
    bool isStretching;
    bool isDragging;
};

const bgfx::EmbeddedShader SHADERS[] = {
    BGFX_EMBEDDED_SHADER(vs_cube),
    BGFX_EMBEDDED_SHADER(fs_cube),
    BGFX_EMBEDDED_SHADER_END()
};

/// Utils

bool LoadScene(SceneData& scene) {
    scene.surface = wpp::gfx::CreateBGFXSurface();
    if (!scene.surface) {
        return false;
    }

    bgfx::RendererType::Enum type = bgfx::getRendererType();
    scene.program = bgfx::createProgram(
        bgfx::createEmbeddedShader(SHADERS, type, "vs_cube"),
        bgfx::createEmbeddedShader(SHADERS, type, "fs_cube"),
        true
    );
    scene.sceneUniform = bgfx::createUniform("u_scene", bgfx::UniformType::Vec4);
    scene.startTime = GetTickCount();

    return bgfx::isValid(scene.program);
}

void FreeScene(SceneData& scene) {
    if (!scene.surface) {
        return;
    }

    if (bgfx::isValid(scene.program)) {
        bgfx::destroy(scene.program);
    }
    bgfx::destroy(scene.sceneUniform);
    wpp::gfx::DestroyBGFXSurface(scene.surface);
    scene.surface = nullptr;
}

void DrawScene(const SceneData& scene, const wpp::Canvas& canvas, float angle) {
    const float values[4] = { angle, float(canvas.width), float(canvas.height), 0 };
    const uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA | BGFX_STATE_BLEND_FUNC_SEPARATE(
        BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA, BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA
    );

    bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, scene.isBackgroundShow ? 0x1A1A24FF : 0x00000000);
    bgfx::setViewMode(0, bgfx::ViewMode::Sequential);

    // Back first.
    for (uint64_t cull : { BGFX_STATE_CULL_CCW, BGFX_STATE_CULL_CW }) {
        bgfx::setUniform(scene.sceneUniform, values);
        bgfx::setVertexCount(36);
        bgfx::setState(state | cull);
        bgfx::submit(0, scene.program);
    }
}

int GetWindowHeight(HWND hwnd) {
    RECT rect;
    GetWindowRect(hwnd, &rect);
    return rect.bottom - rect.top;
}

void SplitContent(const wpp::Canvas& canvas, int contentHeight) {
    int top = contentHeight / 2;
    int bottom = top + canvas.height - contentHeight;

    // Move the "lower" half to the bottom of the canvas, albeit hackily
    // To make up for the gap
    // I wonder if I should automate this as something built in to wpp::gfx...
    memmove(
        canvas.pixels + bottom * canvas.stride,
        canvas.pixels + top * canvas.stride,
        size_t(contentHeight - top) * canvas.stride * sizeof(uint32_t)
    );

    RECT split = {
        0,
        top,
        canvas.width,
        bottom
    };
    wpp::CutRect(canvas, split);
}

/// Window

void AnimateScene(HWND hwnd, SceneData& scene) {
    DWORD now = GetTickCount();
    int prevHeight = GetWindowHeight(hwnd);
    float elapsed = (now - scene.lastTick) * 0.001f;
    scene.lastTick = now;

    scene.splitDur = std::fmod(scene.splitDur + elapsed, SPLIT_ANIM_DUR);
    // Wait!!
    float open = 0.5f - 0.5f * std::cos(scene.splitDur / SPLIT_ANIM_DUR * 6.2831853f);
    if (!scene.isDragging && !IsZoomed(hwnd) && !IsIconic(hwnd) && !wpp::IsAnimating(hwnd)) {

        scene.gap = int(wpp::Scale(hwnd, GAP_SIZE) * open);

        RECT rect;
        GetWindowRect(hwnd, &rect);

        scene.isStretching = true;
        SetWindowPos(
            hwnd, 
            nullptr, 
            0, 
            0,
            rect.right - rect.left,
            scene.closedHeight + scene.gap, // The window is made taller by the gap size to imitate an almost split halves
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
        );
        scene.isStretching = false;
    }

    if (GetWindowHeight(hwnd) == prevHeight) {
        wpp::Redraw(hwnd);
    }
}

void PaintBody(HWND, const wpp::Canvas& canvas, void* user) {
    SceneData& scene = *static_cast<SceneData*>(user);

    // All is drawn, adn then the splitting of the two "parts" is done afterwards
    // its a pretty neat effect! (foreshadowing)
    wpp::Canvas content = canvas;
    if (scene.gap < canvas.height) {
        content.height -= scene.gap;
    }

    if (!wpp::gfx::BeginBGFX(scene.surface, content)) {
        wpp::MakeOpaque(canvas);
        return;
    }

    DrawScene(scene, content, (GetTickCount() - scene.startTime) * 0.001f);
    wpp::gfx::EndBGFX(scene.surface, content);
    SplitContent(canvas, content.height);
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    SceneData& scene = *static_cast<SceneData*>(user);

    switch (msg) {
        case WM_CREATE:
            scene.closedHeight = GetWindowHeight(hwnd);
            scene.lastTick = GetTickCount();
            SetTimer(hwnd, SPLIT_ANIM_TIMER, 16, nullptr);
            break;

        case WM_TIMER:
            if (wParam == SPLIT_ANIM_TIMER) {
                AnimateScene(hwnd, scene);
                return true;
            }

            break;

        case WM_SIZE:
            // Resized by something else, like a DPI change.
            if (wParam == SIZE_RESTORED && !scene.isStretching) {
                int minHeight = wpp::Scale(hwnd, MIN_HEIGHT);
                int height = HIWORD(lParam) - scene.gap;
                scene.closedHeight = height > minHeight ? height : minHeight;
            }

            break;

        case WM_ENTERSIZEMOVE:
            scene.isDragging = true;
            break;

        case WM_EXITSIZEMOVE:
            scene.isDragging = false;
            break;

        case WM_LBUTTONDOWN:
            if (HIWORD(lParam) >= wpp::GetBodyRect(hwnd).top) {
                scene.isBackgroundShow = !scene.isBackgroundShow;
            }

            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            break;
    }

    return false;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int nCmdShow) {
    wpp::EnableDPIAwareness();
    SceneData scene = {};
    scene.isBackgroundShow = true;

    const wchar_t* title = L"bgfx Splitting Example";

    if (!LoadScene(scene)) {
        MessageBoxW(nullptr, L"Direct3D 11 is not available!", title, MB_ICONERROR);
        FreeScene(scene);
        return 1;
    }

    wpp::Options options;
    options.title = title;
    options.titlePosition = wpp::TitlePosition::Center;
    options.titleFont.file = L"Examples/assets/Montserrat-Medium.ttf";
    options.titleFont.size = 16;
    options.topmost = false;
    options.paint = PaintBody;
    options.message = OnMessage;
    options.user = &scene;

    HWND hwnd = wpp::CreateWPPWindow(options);
    if (!hwnd) {
        FreeScene(scene);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    FreeScene(scene);
    return 0;
}
