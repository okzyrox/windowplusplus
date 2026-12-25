// Dismantle Example
// Clicking will Dismantle the window into pieces.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "windowplusplus.h"

#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>

/// Constants
const UINT_PTR FRAME_TIMER = 1;
const int MAX_PARTS = 64;

const float SLASH_DUR = 0.09f; // Secs
const float GLOW_DUR = 0.4f;
const float RESET_DUR = 0.5f;

// Part movement stuff
const float DRIFTING_SIZE = 14;
const float DRIFTING_SPEED = 1.4f;
const float SPREAD_SIZE = 10;
const float SPREAD_SPEED = 16;
const float SPIN_SCALAR = 3;

const float ANGLE_INC = 15;
const float HOLDING_ANGLE_INC = 4;

struct Point {
    float x;
    float y;
};

struct Line {
    Point point;
    Point direction;
};

struct Part {
    Point corners[wpp::MAX_CORNERS];

    int count;
    Point position; // offset pos
    // Movement
    Point burst;
    Point drift;
    Point resetFrom;
    float seperationTime;
    float phase;
    Line cut; // Edge of the cut
    float glow;
};

enum class State {
    Aiming,
    Slashing,
    Resetting
};

struct DismantlerData {
    Part parts[MAX_PARTS];
    int count;

    State state;
    float stateTime;
    Line slash;

    float angle;
    float targetAngle;
    bool isHovering;
    LONGLONG lastTick;
};

/// Utils

float Dot(Point a, Point b) {
    return a.x * b.x + a.y * b.y;
}

// How far a point is from the main cutting line?
float GetSide(const Line& line, Point p) {
    return (p.y - line.point.y) * line.direction.x - (p.x - line.point.x) * line.direction.y;
}

Point GetNormal(const Line& line) {
    return { -line.direction.y, line.direction.x };
}

Line MoveLine(Line line, Point offset) {
    line.point.x += offset.x;
    line.point.y += offset.y;
    return line;
}

float RandomFloat() {
    return std::rand() / float(RAND_MAX);
}

/// Parts

Point GetPosition(HWND hwnd, const DismantlerData& data, const Part& part) {
    if (data.state == State::Resetting) {
        return part.position;
    }

    float amount = wpp::Scale(hwnd, 100) * 0.01f * SPIN_SCALAR * (1 - std::exp(-part.seperationTime));
    return { // Random hover movement
        part.position.x + std::sin(part.seperationTime * 0.9f + part.phase) * amount - std::sin(part.phase) * amount,
        part.position.y + std::sin(part.seperationTime * 1.4f + part.phase * 2) * amount - std::sin(part.phase * 2) * amount
    };
}

Point GetCenter(const Part& part) {
    Point center = {};
    for (int i = 0; i < part.count; ++i) {
        center.x += part.corners[i].x / part.count;
        center.y += part.corners[i].y / part.count;
    }

    return center;
}

void ResetParts(HWND hwnd, DismantlerData& data) {
    RECT body = wpp::GetBodyRect(hwnd);
    float right = float(body.right);
    float bottom = float(body.bottom);

    data.parts[0] = {};
    data.parts[0].count = 4;
    data.parts[0].corners[1] = { right, 0 };
    data.parts[0].corners[2] = { right, bottom };
    data.parts[0].corners[3] = { 0, bottom };
    data.count = 1;
}

void AddCorner(Part* part, Point corner) {
    if (part->count < wpp::MAX_CORNERS) {
        part->corners[part->count] = corner;
    }

    ++part->count;
}

// Splits a part along a line
bool CutPart(const Part& part, const Line& line, float smallest, Part* above, Part* below) {
    *above = part;
    *below = part;
    above->count = below->count = 0;
    float highest = 0;
    float lowest = 0;

    for (int i = 0; i < part.count; ++i) {
        Point a = part.corners[i];
        Point b = part.corners[(i + 1) % part.count];
        float sideA = GetSide(line, a);
        float sideB = GetSide(line, b);
        highest = std::max(highest, sideA);
        lowest = std::min(lowest, sideA);

        if (sideA >= 0) {
            AddCorner(above, a);
        }
        if (sideA <= 0) {
            AddCorner(below, a);
        }
        if ((sideA > 0 && sideB < 0) || (sideA < 0 && sideB > 0)) {
            float t = sideA / (sideA - sideB);
            Point middle = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
            AddCorner(above, middle);
            AddCorner(below, middle);
        }
    }

    return highest > smallest && lowest < -smallest && above->count <= wpp::MAX_CORNERS && below->count <= wpp::MAX_CORNERS;
}

void PushPart(HWND hwnd, Part& part, Point normal, float side) {
    float scale = wpp::Scale(hwnd, 100) * 0.01f;
    float distance = std::sqrt(Dot(part.position, part.position)) / (50 * scale);
    float amount = side * scale / (1 + distance * distance);

    part.burst.y += normal.y * SPREAD_SIZE * amount;
    amount *= 0.7f + RandomFloat() * 0.6f;
    part.burst.x += normal.x * SPREAD_SIZE * amount;

    part.drift.x += normal.x * DRIFTING_SIZE * amount;
    part.drift.y += normal.y * DRIFTING_SIZE * amount;
}

void CutParts(HWND hwnd, DismantlerData& data, const Line& line) {
    Point normal = GetNormal(line);
    float smallest = float(wpp::Scale(hwnd, 5));
    int count = data.count;

    for (int i = 0; i < count; ++i) {
        Part& part = data.parts[i];
        Point position = GetPosition(hwnd, data, part);
        Line local = MoveLine(line, { -position.x, -position.y });
        Part above, below;

        if (data.count >= MAX_PARTS || !CutPart(part, local, smallest, &above, &below)) {
            // Cuts on nothing will still push things apart as well!!
            // only when near the borders of existing cuts though mostly
            PushPart(hwnd, part, normal, GetSide(local, GetCenter(part)) < 0 ? -1.0f : 1.0f);
            continue;
        }

        for (Part* half : { &above, &below }) {
            half->position = position;
            half->seperationTime = 0;
            half->phase = RandomFloat() * 6.2831853f;
            half->cut = local;
            half->glow = 1;
            PushPart(hwnd, *half, normal, half == &above ? 1.0f : -1.0f);
        }

        part = above;
        data.parts[data.count++] = below;
    }
}

void MoveParts(DismantlerData& data, float elapsed) {
    float burst = 1 - std::exp(-SPREAD_SPEED * elapsed); // On Cut
    float drift = 1 - std::exp(-DRIFTING_SPEED * elapsed); // After Cut

    for (int i = 0; i < data.count; ++i) {
        Part& part = data.parts[i];
        part.position.x += part.burst.x * burst + part.drift.x * drift;
        part.position.y += part.burst.y * burst + part.drift.y * drift;
        part.burst = { part.burst.x * (1 - burst), part.burst.y * (1 - burst) };
        part.drift = { part.drift.x * (1 - drift), part.drift.y * (1 - drift) };

        part.seperationTime += elapsed;
        part.glow = std::max(0.0f, part.glow - elapsed / GLOW_DUR);
    }
}

void ShowParts(HWND hwnd, const DismantlerData& data) {
    if (data.count == 1) {
        wpp::SetPieces(hwnd, nullptr, 0);
        return;
    }

    RECT body = wpp::GetBodyRect(hwnd);
    wpp::Piece pieces[MAX_PARTS];

    for (int i = 0; i < data.count; ++i) {
        const Part& part = data.parts[i];
        Point position = GetPosition(hwnd, data, part);
        wpp::Piece& piece = pieces[i];

        piece = {};
        piece.source = { body.right, body.bottom, 0, 0 };
        piece.offset = { std::lround(position.x), std::lround(position.y) };
        piece.cornerCount = part.count;

        for (int j = 0; j < part.count; ++j) {
            POINT corner = { std::lround(part.corners[j].x), std::lround(part.corners[j].y) };
            piece.corners[j] = corner;

            // Includes the soft edges
            piece.source.left = std::max(0L, std::min(piece.source.left, corner.x - 1));
            piece.source.top = std::max(0L, std::min(piece.source.top, corner.y - 1));
            piece.source.right = std::min(body.right, std::max(piece.source.right, corner.x + 1));
            piece.source.bottom = std::min(body.bottom, std::max(piece.source.bottom, corner.y + 1));
        }
    }

    wpp::SetPieces(hwnd, pieces, data.count);
}

/// Dismantle Aiming

Point GetCursor(HWND hwnd) {
    POINT cursor;
    RECT window;
    GetCursorPos(&cursor);
    GetWindowRect(hwnd, &window);
    return {
        float(cursor.x - window.left),
        float(cursor.y - window.top)
    };
}

Line GetAim(HWND hwnd, const DismantlerData& data) {
    float radians = data.angle * 0.0174532925f;
    return {
        GetCursor(hwnd),
        {
            std::cos(radians), 
            std::sin(radians)
        } 
    };
}

bool CanMove(HWND hwnd) {
    return !IsIconic(hwnd) && !wpp::IsAnimating(hwnd);
}

/// Drawing

void PaintBody(HWND hwnd, const wpp::Canvas& canvas, void*) {
    int grid = wpp::Scale(hwnd, 40);
    const uint32_t light = 0x0C0C0C;

    uint32_t* first = canvas.pixels;
    for (int x = 0; x < canvas.width; ++x) {
        uint32_t red = 60 + 170 * x / canvas.width;
        first[x] = (0xFF000082 | red << 16) + (x % grid == 0 ? light : 0);
    }

    for (int y = canvas.height - 1; y >= 0; --y) {
        uint32_t* row = canvas.pixels + y * canvas.stride;
        uint32_t green = 40 + 90 * y / canvas.height;
        uint32_t added = (green << 8) + (y % grid == 0 ? light : 0);

        for (int x = 0; x < canvas.width; ++x) {
            row[x] = first[x] + added;
        }
    }
}

void AddWhite(uint32_t& pixel, float amount) {
    uint32_t mix = uint32_t(std::max(0.0f, std::min(amount, 1.0f)) * 256);
    uint32_t result = 0;

    for (int shift = 0; shift < 32; shift += 8) {
        uint32_t channel = pixel >> shift & 255;
        result |= (channel + ((255 - channel) * mix >> 8)) << shift;
    }

    pixel = result;
}

bool IsInside(const Part& part, Point p) {
    for (int i = 0; i < part.count; ++i) {
        Point a = part.corners[i];
        Point b = part.corners[(i + 1) % part.count];
        if ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) < -0.5f * (std::fabs(b.x - a.x) + std::fabs(b.y - a.y))) {
            return false;
        }
    }

    return true;
}

template <typename GetLight>
void DrawLine(const wpp::Canvas& canvas, const Part& part, const Line& line, float thickness, GetLight lumCb) {
    Point normal = GetNormal(line);
    float reach = thickness / 2 + 1;
    bool isSteep = std::fabs(normal.x) > std::fabs(normal.y);

    // Nearest longest side only
    int length = isSteep ? canvas.height : canvas.width;
    int width = isSteep ? canvas.width : canvas.height;
    float slope = isSteep ? line.direction.x / line.direction.y : line.direction.y / line.direction.x;
    float spread = reach / std::max(std::fabs(normal.x), std::fabs(normal.y));

    for (int i = 0; i < length; ++i) {
        float middle = isSteep ? line.point.x + (i - line.point.y) * slope : line.point.y + (i - line.point.x) * slope;
        int first = int(std::max(0.0f, std::min(middle - spread, float(width))));
        int last = int(std::max(-1.0f, std::min(middle + spread + 1, float(width - 1))));

        for (int j = first; j <= last; ++j) {
            Point p = isSteep ? Point{ float(j), float(i) } : Point{ float(i), float(j) };
            float edge = thickness / 2 + 0.5f - std::fabs(GetSide(line, p));
            if (edge <= 0 || !IsInside(part, p)) {
                continue;
            }

            float along = (p.x - line.point.x) * line.direction.x + (p.y - line.point.y) * line.direction.y;
            uint32_t& pixel = canvas.pixels[int(p.y) * canvas.stride + int(p.x)];
            AddWhite(pixel, std::min(edge, 1.0f) * lumCb(along));
        }
    }
}

void DrawLines(HWND hwnd, const wpp::Canvas& canvas, void* user) {
    const DismantlerData& data = *static_cast<DismantlerData*>(user);
    GdiFlush();

    float dash = float(wpp::Scale(hwnd, 10));
    float thin = float(wpp::Scale(hwnd, 2));
    float thick = float(wpp::Scale(hwnd, 4));
    // also includes the titlebar as well for cut previews since it DOES get cut
    float size = std::sqrt(float(canvas.width) * canvas.width + float(canvas.height) * canvas.height);
    Line aim = GetAim(hwnd, data);

    for (int i = 0; i < data.count; ++i) {
        const Part& part = data.parts[i];
        Point position = GetPosition(hwnd, data, part);
        Point back = { -position.x, -position.y };

        if (part.glow > 0) {
            DrawLine(canvas, part, part.cut, thick * 2 * part.glow, [&](float) {
                return part.glow;
            });
        }

        if (data.state == State::Slashing) {
            float tip = -size + size * 2 * data.stateTime / SLASH_DUR;
            DrawLine(canvas, part, MoveLine(data.slash, back), thick, [&](float along) {
                return along < tip ? 1.0f : 0.0f;
            });
        } else if (data.state == State::Aiming && data.isHovering) {
            DrawLine(canvas, part, MoveLine(aim, back), thin, [&](float along) {
                return std::fmod(along + size * 4, dash * 2) < dash ? 0.85f : 0.15f;
            });
        }
    }
}

/// Window

void UpdateFrame(HWND hwnd, DismantlerData& data, float elapsed) {
    if (!CanMove(hwnd)) {
        return;
    }

    data.angle += (data.targetAngle - data.angle) * (1 - std::exp(-18 * elapsed));
    data.stateTime += elapsed;

    if (data.state == State::Slashing && data.stateTime >= SLASH_DUR) {
        data.state = State::Aiming;
        CutParts(hwnd, data, data.slash);
    }

    if (data.state == State::Resetting) {
        float t = std::min(data.stateTime / RESET_DUR, 1.0f);
        float left = t < 0.5f ? 1 - 4 * t * t * t : 4 * (1 - t) * (1 - t) * (1 - t);

        for (int i = 0; i < data.count; ++i) {
            Part& part = data.parts[i];
            part.position = { part.resetFrom.x * left, part.resetFrom.y * left };
        }

        if (t >= 1) {
            data.state = State::Aiming;
            ResetParts(hwnd, data);
        }
    } else if (data.count > 1) {
        MoveParts(data, elapsed);
    }

    ShowParts(hwnd, data);
    wpp::Redraw(hwnd);
}

void StartReset(HWND hwnd, DismantlerData& data) {
    if (data.count == 1 || data.state == State::Resetting) {
        return;
    }

    for (int i = 0; i < data.count; ++i) {
        Part& part = data.parts[i];
        part.resetFrom = part.position = GetPosition(hwnd, data, part);
        part.glow = 0;
    }

    data.state = State::Resetting;
    data.stateTime = 0;
}

bool OnMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT*, void* user) {
    DismantlerData& data = *static_cast<DismantlerData*>(user);

    switch (msg) {
        case WM_TIMER:
            if (wParam == FRAME_TIMER) {
                LARGE_INTEGER now, frequency;
                QueryPerformanceCounter(&now);
                QueryPerformanceFrequency(&frequency);

                float elapsed = float(double(now.QuadPart - data.lastTick) / frequency.QuadPart);
                data.lastTick = now.QuadPart;
                UpdateFrame(hwnd, data, std::min(elapsed, 0.1f));
                return true;
            }

            break;

        case WM_MOUSEMOVE:
            data.isHovering = GET_Y_LPARAM(lParam) >= wpp::GetBodyRect(hwnd).top;
            break;

        case WM_MOUSELEAVE:
            data.isHovering = false;
            break;

        case WM_LBUTTONDOWN:
            if (GET_Y_LPARAM(lParam) >= wpp::GetBodyRect(hwnd).top && data.state == State::Aiming && CanMove(hwnd)) {
                data.slash = GetAim(hwnd, data);
                data.state = State::Slashing;
                data.stateTime = 0;
            }

            break;

        case WM_KEYDOWN: {
            bool isHeld = lParam & (1 << 30);
            if (wParam == 'R') {
                data.targetAngle += isHeld ? HOLDING_ANGLE_INC : ANGLE_INC;
            } else if (wParam == VK_SPACE && !isHeld) {
                StartReset(hwnd, data);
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

    static DismantlerData data;
    data.angle = data.targetAngle = -30;

    wpp::Options options;
    options.title = L"Dismantle";
    // options.width = 1280;
    // options.height = 720;
    options.resizable = false;
    options.pieceWindows = true;
    options.paint = PaintBody;
    options.overlay = DrawLines;
    options.message = OnMessage;
    options.user = &data;

    HWND hwnd = wpp::CreateWPPWindow(options);
    if (!hwnd) {
        return 1;
    }

    ResetParts(hwnd, data);
    ShowWindow(hwnd, nCmdShow);
    SetTimer(hwnd, FRAME_TIMER, USER_TIMER_MINIMUM, nullptr);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return 0;
}
