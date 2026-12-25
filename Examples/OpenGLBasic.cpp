// Basic OpenGL Example
// A spinning cube! Click to toggle the background.

#include "windowplusplus_opengl.h"

#define GLAD_GL_IMPLEMENTATION
#include "glad/gl.h"

const UINT_PTR FRAME_TIMER = 1;

/// Scene

struct SceneData {
    wpp::gl::GLSurface* surface;
    GLuint program;
    GLuint vertexArray;
    GLint angleUniform;
    GLint sizeUniform;
    DWORD startTime;
    bool isBackgroundShow;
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

/// Window

void PaintBody(HWND, const wpp::Canvas& canvas, void* user) {
    SceneData& scene = *static_cast<SceneData*>(user);

    if (!wpp::gl::BeginGL(scene.surface, canvas)) {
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
    glUniform2f(scene.sizeUniform, float(canvas.width), float(canvas.height));

    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, 36);

    wpp::gl::EndGL(scene.surface, canvas);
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

    const wchar_t* title = L"OpenGL Example";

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
