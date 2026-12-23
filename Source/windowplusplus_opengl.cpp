#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus_opengl.h"

#include <GL/gl.h>
#include <algorithm>
#include <cstdlib>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "opengl32.lib")
#endif

namespace wpp::gl { // Begin WPP::GL Namespace
namespace { // Begin Global Namespace

const wchar_t* GL_CLASS_NAME = L"WPPOpenGL";

/// Some header utils for 1.1+
constexpr GLenum BGRA = 0x80E1;
constexpr GLenum UNSIGNED_INT_8888_REV = 0x8367;
constexpr GLenum DEPTH24_STENCIL8 = 0x88F0;
constexpr GLenum DEPTH_STENCIL_ATTACHMENT = 0x821A;
constexpr GLenum COLOR_ATTACHMENT = 0x8CE0;
constexpr GLenum FRAMEBUFFER = 0x8D40;
constexpr GLenum READ_FRAMEBUFFER = 0x8CA8;
constexpr GLenum DRAW_FRAMEBUFFER = 0x8CA9;
constexpr GLenum FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GLenum RENDERBUFFER = 0x8D41;
constexpr GLenum MAX_SAMPLES = 0x8D57;
constexpr GLenum PIXEL_PACK_BUFFER = 0x88EB;
constexpr GLenum FRAMEBUFFER_SRGB = 0x8DB9;

/// OpenGL 1.1/2+ Compat
constexpr int CONTEXT_MAJOR = 0x2091;
constexpr int CONTEXT_MINOR = 0x2092;
constexpr int CONTEXT_PROFILE = 0x9126;
constexpr int CONTEXT_CORE = 1;
constexpr int CONTEXT_COMPATIBILITY = 2;

using CreateContextProc = HGLRC (WINAPI*)(HDC, HGLRC, const int*);

struct GLFunctions {
    void (APIENTRY* GenFramebuffers)(GLsizei, GLuint*);
    void (APIENTRY* DeleteFramebuffers)(GLsizei, const GLuint*);
    void (APIENTRY* BindFramebuffer)(GLenum, GLuint);
    GLenum (APIENTRY* CheckFramebufferStatus)(GLenum);
    void (APIENTRY* FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
    void (APIENTRY* BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
    void (APIENTRY* GenRenderbuffers)(GLsizei, GLuint*);
    void (APIENTRY* DeleteRenderbuffers)(GLsizei, const GLuint*);
    void (APIENTRY* BindRenderbuffer)(GLenum, GLuint);
    void (APIENTRY* RenderbufferStorageMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
    void (APIENTRY* BindBuffer)(GLenum, GLuint);
};

enum Target {
    TARGET_DRAW, // What the app draws to
    TARGET_RESOLVE,
    TARGET_FLIPPED, // alike the apps Canvas
    TARGET_COUNT
};

} // End Global Namespace

struct GLSurface {
    HWND hwnd;
    HDC dc;
    HGLRC context;
    GLFunctions gl;
    int samples;

    GLuint framebuffers[TARGET_COUNT];
    GLuint colors[TARGET_COUNT];
    GLuint depth;
    int width;
    int height;

    // Restored after each frame.
    HDC previousDC;
    HGLRC previousContext;
};

namespace { // Begin Global Namespace

template <typename T>
bool LoadProc(T& proc, const char* name) {
    proc = reinterpret_cast<T>(GetGLProc(name));
    return proc != nullptr;
}

bool LoadGLFunctions(GLFunctions& gl) {
    // I would use glad although I dont want too many dependencies outside of examples.
    return LoadProc(gl.GenFramebuffers, "glGenFramebuffers") &&
        LoadProc(gl.DeleteFramebuffers, "glDeleteFramebuffers") &&
        LoadProc(gl.BindFramebuffer, "glBindFramebuffer") &&
        LoadProc(gl.CheckFramebufferStatus, "glCheckFramebufferStatus") &&
        LoadProc(gl.FramebufferRenderbuffer, "glFramebufferRenderbuffer") &&
        LoadProc(gl.BlitFramebuffer, "glBlitFramebuffer") &&
        LoadProc(gl.GenRenderbuffers, "glGenRenderbuffers") &&
        LoadProc(gl.DeleteRenderbuffers, "glDeleteRenderbuffers") &&
        LoadProc(gl.BindRenderbuffer, "glBindRenderbuffer") &&
        LoadProc(gl.RenderbufferStorageMultisample, "glRenderbufferStorageMultisample") &&
        LoadProc(gl.BindBuffer, "glBindBuffer");
}

bool CreateHiddenWindow(GLSurface* s) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};

    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = instance;
    wc.lpszClassName = GL_CLASS_NAME;
    RegisterClassW(&wc);

    s->hwnd = CreateWindowExW(
        0, GL_CLASS_NAME, L"", WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, instance, nullptr
    );

    if (!s->hwnd) {
        return false;
    }

    s->dc = GetDC(s->hwnd);
    PIXELFORMATDESCRIPTOR format = {};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;

    return SetPixelFormat(s->dc, ChoosePixelFormat(s->dc, &format), &format);
}

bool CreateContext(GLSurface* s, const GLOptions& options) {
    // Force older contexts so we can load extensions to create a newer context...
    // a bit hacky I know.
    HGLRC basic = wglCreateContext(s->dc);
    if (!basic) {
        return false;
    }

    CreateContextProc create = nullptr;
    if (wglMakeCurrent(s->dc, basic) && LoadProc(create, "wglCreateContextAttribsARB")) {
        const int attributes[] = {
            CONTEXT_MAJOR, options.major,
            CONTEXT_MINOR, options.minor,
            CONTEXT_PROFILE, options.compatibility ? CONTEXT_COMPATIBILITY : CONTEXT_CORE,
            0
        };

        s->context = create(s->dc, nullptr, attributes);
    }

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(basic);

    return s->context && wglMakeCurrent(s->dc, s->context);
}

void FreeTargets(GLSurface* s) {
    s->gl.DeleteFramebuffers(TARGET_COUNT, s->framebuffers);
    s->gl.DeleteRenderbuffers(TARGET_COUNT, s->colors);
    s->gl.DeleteRenderbuffers(1, &s->depth);

    std::fill(s->framebuffers, s->framebuffers + TARGET_COUNT, 0u);
    std::fill(s->colors, s->colors + TARGET_COUNT, 0u);
    s->depth = 0;
    s->width = 0;
    s->height = 0;
}

bool ResizeTargets(GLSurface* s, int w, int h) {
    if (s->width == w && s->height == h) {
        return true;
    }

    const GLFunctions& gl = s->gl;
    FreeTargets(s);
    gl.GenFramebuffers(TARGET_COUNT, s->framebuffers);
    gl.GenRenderbuffers(TARGET_COUNT, s->colors);
    gl.GenRenderbuffers(1, &s->depth);

    bool fbDone = true;
    for (int i = 0; i < TARGET_COUNT; ++i) {
        int samples = i == TARGET_DRAW ? s->samples : 0;

        gl.BindFramebuffer(FRAMEBUFFER, s->framebuffers[i]);
        gl.BindRenderbuffer(RENDERBUFFER, s->colors[i]);
        gl.RenderbufferStorageMultisample(RENDERBUFFER, samples, GL_RGBA8, w, h);
        gl.FramebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT, RENDERBUFFER, s->colors[i]);

        if (i == TARGET_DRAW) {
            gl.BindRenderbuffer(RENDERBUFFER, s->depth);
            gl.RenderbufferStorageMultisample(RENDERBUFFER, samples, DEPTH24_STENCIL8, w, h);
            gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_STENCIL_ATTACHMENT, RENDERBUFFER, s->depth);
        }

        fbDone = fbDone && gl.CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
    }

    gl.BindRenderbuffer(RENDERBUFFER, 0);

    if (!fbDone) {
        FreeTargets(s);
        return false;
    }

    s->width = w;
    s->height = h;
    return true;
}

void CopyTarget(const GLSurface* s, Target from, Target to, bool flip) {
    s->gl.BindFramebuffer(READ_FRAMEBUFFER, s->framebuffers[from]);
    s->gl.BindFramebuffer(DRAW_FRAMEBUFFER, s->framebuffers[to]);
    s->gl.BlitFramebuffer(
        0, 0, s->width, s->height,
        0, flip ? s->height : 0, s->width, flip ? 0 : s->height,
        GL_COLOR_BUFFER_BIT, GL_NEAREST
    );
}

void ReadPixels(const GLSurface* s, const Canvas& canvas) {
    GLint alignment = 0;
    GLint rowLength = 0;
    GLint skipRows = 0;
    GLint skipPixels = 0;
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skipRows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipPixels);

    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glPixelStorei(GL_PACK_ROW_LENGTH, canvas.stride);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);

    s->gl.BindBuffer(PIXEL_PACK_BUFFER, 0);
    s->gl.BindFramebuffer(READ_FRAMEBUFFER, s->framebuffers[TARGET_FLIPPED]);
    glReadPixels(0, 0, s->width, s->height, BGRA, UNSIGNED_INT_8888_REV, canvas.pixels);

    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, rowLength);
    glPixelStorei(GL_PACK_SKIP_ROWS, skipRows);
    glPixelStorei(GL_PACK_SKIP_PIXELS, skipPixels);
}

void RestoreContext(GLSurface* s) {
    if (s->previousContext != s->context) {
        wglMakeCurrent(s->previousDC, s->previousContext);
    }

    s->previousDC = nullptr;
    s->previousContext = nullptr;
}

} // End Global Namespace


/// GL: General
void* GetGLProc(const char* name) {
    void* proc = reinterpret_cast<void*>(wglGetProcAddress(name));

    // Even safer validation check... cause drivers are fickle
    INT_PTR value = reinterpret_cast<INT_PTR>(proc);
    if (value >= -1 && value <= 3) {
        // OpenGL 1.1 compat
        proc = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"), name));
    }

    return proc;
}

GLSurface* CreateGLSurface(const GLOptions& options) {
    GLSurface* s = static_cast<GLSurface*>(std::calloc(1, sizeof(GLSurface)));
    if (!s) {
        return nullptr;
    }

    HDC previousDC = wglGetCurrentDC();
    HGLRC previousContext = wglGetCurrentContext();

    if (!CreateHiddenWindow(s) || !CreateContext(s, options) || !LoadGLFunctions(s->gl)) {
        DestroyGLSurface(s);
        wglMakeCurrent(previousDC, previousContext);
        return nullptr;
    }

    GLint maxSamples = 0;
    glGetIntegerv(MAX_SAMPLES, &maxSamples);
    s->samples = std::max(0, std::min(options.samples, int(maxSamples)));

    return s;
}

void DestroyGLSurface(GLSurface* surface) {
    if (!surface) {
        return;
    }

    if (surface->context) {
        if (wglGetCurrentContext() == surface->context) {
            wglMakeCurrent(nullptr, nullptr);
        }

        wglDeleteContext(surface->context);
    }

    if (surface->hwnd) {
        DestroyWindow(surface->hwnd);
    }

    std::free(surface);
}

/// GL: Drawing
bool MakeGLCurrent(GLSurface* surface) {
    return surface && wglMakeCurrent(surface->dc, surface->context);
}

bool BeginGL(GLSurface* surface, const Canvas& canvas) {
    if (!surface || canvas.width <= 0 || canvas.height <= 0) {
        return false;
    }

    surface->previousDC = wglGetCurrentDC();
    surface->previousContext = wglGetCurrentContext();

    bool current = surface->previousContext == surface->context || MakeGLCurrent(surface);
    if (!current || !ResizeTargets(surface, canvas.width, canvas.height)) {
        RestoreContext(surface);
        return false;
    }

    surface->gl.BindFramebuffer(FRAMEBUFFER, surface->framebuffers[TARGET_DRAW]);
    glViewport(0, 0, canvas.width, canvas.height);
    return true;
}

bool EndGL(GLSurface* surface, const Canvas& canvas) {
    if (!surface || wglGetCurrentContext() != surface->context) {
        return false;
    }

    bool matches = surface->width == canvas.width && surface->height == canvas.height;
    if (matches) {
        GLboolean canScissor = glIsEnabled(GL_SCISSOR_TEST);
        GLboolean canSRGB = glIsEnabled(FRAMEBUFFER_SRGB);
        glDisable(GL_SCISSOR_TEST);
        glDisable(FRAMEBUFFER_SRGB);

        CopyTarget(surface, TARGET_DRAW, TARGET_RESOLVE, false);
        CopyTarget(surface, TARGET_RESOLVE, TARGET_FLIPPED, true);

        GdiFlush();
        ReadPixels(surface, canvas);

        if (canScissor) {
            glEnable(GL_SCISSOR_TEST);
        }

        if (canSRGB) {
            glEnable(FRAMEBUFFER_SRGB);
        }
    }

    RestoreContext(surface);
    return matches;
}

} // End WPP::GL Namespace
