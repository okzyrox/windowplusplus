// OpenGL Example
// A cube that splits in two viewports.

#include "windowplusplus_opengl.h"

#define GLAD_GL_IMPLEMENTATION
#include "glad/gl.h"

#include <cmath>
#include <cstring>

const UINT_PTR SPLIT_ANIM_TIMER = 1;
const float SPLIT_ANIM_DUR = 6; // Secs
const int GAP_SIZE = 160;
const int MIN_HEIGHT = 80;

/// Scene

struct SceneData {
    // Render
    wpp::gl::GLSurface* surface;
    GLuint program;
    GLuint vertexArray;
    GLint angleUniform;
    GLint sizeUniform;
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

const char* VERTEX_SHADER = R"(#version 330 core
uniform float angle;
uniform vec2 size;
out vec3 color;
out vec2 corner;

const vec2 corners[6] = vec2[](
    vec2(-1, -1), vec2(1, -1), vec2(1, 1),
    vec2(-1, -1), vec2(1, 1), vec2(-1, 1)
);

mat2 turn(float a) { 
    return mat2(cos(a), sin(a), -sin(a), cos(a));
}

void main() {
    int face = gl_VertexID / 6;
    float side = 1.0 - 2.0 * (face % 2);
    corner = corners[gl_VertexID % 6];
    color = 0.5 + 0.5 * cos(vec3(0, 2, 4) + float(face));

    // Cube 
    vec3 p = vec3(corner.x * side, corner.y, side);
    p = face < 2 ? p : face < 4 ? p.zxy : p.yzx;
    p.xz = turn(-angle) * p.xz;
    p.yz = turn(angle * 0.6) * p.yz;

    // Cam
    gl_Position = vec4(p.xy * 2.4 * min(size.x, size.y) / size, 0, 5.0 - p.z);
}
)";

const char* FRAGMENT_SHADER = R"(#version 330 core
in vec3 color;
in vec2 corner;
out vec4 result;

void main() {
    float edge = max(abs(corner.x), abs(corner.y));
    result = vec4(color, smoothstep(0.85, 0.85 + fwidth(edge), edge));
}
)";

/// Utils

void LoadShader(GLuint program, GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    glAttachShader(program, shader);
    glDeleteShader(shader);
}

bool LoadGLScene(SceneData& scene) {
    scene.surface = wpp::gl::CreateGLSurface();
    if (!scene.surface || !gladLoadGL(reinterpret_cast<GLADloadfunc>(wpp::gl::GetGLProc))) {
        return false;
    }

    scene.program = glCreateProgram();
    LoadShader(scene.program, GL_VERTEX_SHADER, VERTEX_SHADER);
    LoadShader(scene.program, GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
    glLinkProgram(scene.program);

    GLint linked = GL_FALSE;
    glGetProgramiv(scene.program, GL_LINK_STATUS, &linked);

    scene.angleUniform = glGetUniformLocation(scene.program, "angle");
    scene.sizeUniform = glGetUniformLocation(scene.program, "size");
    glGenVertexArrays(1, &scene.vertexArray);
    scene.startTime = GetTickCount();

    return linked == GL_TRUE;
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
    // I wonder if I should automate this as something built in to wpp::gl...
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

    if (!wpp::gl::BeginGL(scene.surface, content)) {
        wpp::MakeOpaque(canvas);
        return;
    }

    if (scene.isBackgroundShow) {
        glClearColor(0.1f, 0.1f, 0.14f, 1);
    } else {
        glClearColor(0, 0, 0, 0);
    }

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(scene.program);
    glBindVertexArray(scene.vertexArray);
    glUniform1f(scene.angleUniform, (GetTickCount() - scene.startTime) * 0.001f);
    glUniform2f(scene.sizeUniform, float(content.width), float(content.height));

    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    wpp::gl::EndGL(scene.surface, content);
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

    const wchar_t* title = L"OpenGL Splitting Example";

    if (!LoadGLScene(scene)) {
        MessageBoxW(nullptr, L"OpenGL 3.3 is not available!", title, MB_ICONERROR);
        wpp::gl::DestroyGLSurface(scene.surface);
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
        wpp::gl::DestroyGLSurface(scene.surface);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    wpp::gl::DestroyGLSurface(scene.surface);
    return 0;
}
