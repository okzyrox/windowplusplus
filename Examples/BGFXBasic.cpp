// Basic bgfx Example
// Identical to OpenGL Example

#include "windowplusplus_bgfx.h"

#include <initializer_list>

#define BGFX_PLATFORM_SUPPORTS_ESSL 0
#define BGFX_PLATFORM_SUPPORTS_WGSL 0
#include <bgfx/embedded_shader.h>
#include "shaders/cube.h" // Compiled for other renderers.

const UINT_PTR FRAME_TIMER = 1;

/// Scene

struct SceneData {
    wpp::gfx::BGFXSurface* surface;
    bgfx::ProgramHandle program;
    bgfx::UniformHandle sceneUniform;
    DWORD startTime;
    bool isBackgroundShow;
};

const bgfx::EmbeddedShader SHADERS[] = {
    BGFX_EMBEDDED_SHADER(vs_cube),
    BGFX_EMBEDDED_SHADER(fs_cube),
    BGFX_EMBEDDED_SHADER_END()
};

const bgfx::RendererType::Enum RENDERERS[] = {
    bgfx::RendererType::Direct3D11,
    bgfx::RendererType::Direct3D12,
    bgfx::RendererType::Vulkan,
    bgfx::RendererType::OpenGL
};

bool LoadScene(SceneData& scene, bgfx::RendererType::Enum renderer) {
    scene.surface = wpp::gfx::CreateBGFXSurface({ renderer });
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

/// Window

void PaintBody(HWND, const wpp::Canvas& canvas, void* user) {
    SceneData& scene = *static_cast<SceneData*>(user);

    if (!wpp::gfx::BeginBGFX(scene.surface, canvas)) {
        wpp::MakeOpaque(canvas);
        return;
    }

    DrawScene(scene, canvas, (GetTickCount() - scene.startTime) * 0.001f);
    wpp::gfx::EndBGFX(scene.surface, canvas);
}

void ShowRenderer(HWND hwnd) {
    wchar_t title[64];
    wsprintfW(title, L"bgfx Example (%hs)", bgfx::getRendererName(bgfx::getRendererType()));
    SetWindowTextW(hwnd, title);
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    SceneData& scene = *static_cast<SceneData*>(user);

    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, FRAME_TIMER, 16, nullptr);
            break;

        case WM_TIMER:
            if (wParam == FRAME_TIMER) {
                wpp::Redraw(hwnd); // Manually redraw.
                return true;
            }

            break;

        case WM_LBUTTONDOWN:
            if (HIWORD(lParam) >= wpp::GetBodyRect(hwnd).top) {
                scene.isBackgroundShow = !scene.isBackgroundShow;
            }

            break;

        case WM_KEYDOWN:
            if (wParam >= '1' && wParam <= '4') {
                bgfx::RendererType::Enum before = bgfx::getRendererType();
                FreeScene(scene);
                if (!LoadScene(scene, RENDERERS[wParam - '1'])) {
                    FreeScene(scene);
                    LoadScene(scene, before);
                }
                ShowRenderer(hwnd);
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

    scene.startTime = GetTickCount();
    const wchar_t* title = L"bgfx Example";

    if (!LoadScene(scene, RENDERERS[0])) {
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

    ShowRenderer(hwnd);
    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    FreeScene(scene);
    return 0;
}
