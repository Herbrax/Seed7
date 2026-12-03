#pragma once
// Seed7 ImGui-compatibility shim.
//
// The UI code was written against the handful of Dear ImGui types and draw-list
// calls it actually used (ImVec2, ImU32, ImFont, a background ImDrawList with
// Add{Rect,RectFilled,Circle,CircleFilled,Triangle,Text}, plus font loading and
// the NewFrame/Render frame hooks). This header reimplements exactly that
// surface on top of the Seed7 software renderer (gfx), so the UI keeps drawing
// in immediate painter's order while every glyph is baked crisp per pixel size.
//
// It is intentionally minimal: not a general ImGui, just the slice ui.cpp needs.
#include <cstdint>
#include <cstddef>
#include <cmath>
#include "gfx.h"

// ----------------------------------------------------------------- basic types
struct ImVec2 {
    float x = 0, y = 0;
    ImVec2() {}
    ImVec2(float _x, float _y) : x(_x), y(_y) {}
};

using ImU32 = std::uint32_t;

// Same byte layout as gfx::rgba (R | G<<8 | B<<16 | A<<24), constexpr so it can
// initialise the file-scope palette constants.
#define IM_COL32(r, g, b, a) (::gfx::rgba((r), (g), (b), (a)))

enum ImDrawFlags_ { ImDrawFlags_None = 0 };
enum ImGuiBackendFlags_ { ImGuiBackendFlags_RendererHasTextures = 1 << 10 };

#define IMGUI_CHECKVERSION() ((void)0)

// --------------------------------------------------------------------- fonts
struct ImFont {
    int id = 0;  // gfx::FontId
    // ImGui's CalcTextSizeA: width of the (unwrapped here) run, height == size.
    ImVec2 CalcTextSizeA(float size, float /*max_width*/, float /*wrap_width*/,
                         const char *text, const char *text_end = nullptr) const {
        return ImVec2(::gfx::text_w(id, size, text, text_end), ::gfx::line_h(id, size));
    }
};

struct ImFontConfig {
    bool FontDataOwnedByAtlas = true;
    int OversampleH = 1, OversampleV = 1;
    ImFontConfig() {}
};

struct ImFontAtlas {
    ImFont *AddFontFromMemoryTTF(void *data, int len, float size_px,
                                 const ImFontConfig *cfg = nullptr);
};

// ----------------------------------------------------------------- draw list
// Every call draws immediately into the canvas gfx is currently bound to.
struct ImDrawList {
    void AddText(ImFont *font, float size, const ImVec2 &pos, ImU32 col,
                 const char *text, const char *text_end = nullptr) {
        ::gfx::text(font->id, size, pos.x, pos.y, col, text, text_end);
    }
    void AddRectFilled(const ImVec2 &a, const ImVec2 &b, ImU32 col,
                       float rounding = 0.0f, int /*flags*/ = 0) {
        ::gfx::rounded_rect(a.x, a.y, b.x - a.x, b.y - a.y, rounding, col);
    }
    void AddRect(const ImVec2 &a, const ImVec2 &b, ImU32 col, float rounding = 0.0f,
                 int /*flags*/ = 0, float thickness = 1.0f) {
        ::gfx::stroke_rounded_rect(a.x, a.y, b.x - a.x, b.y - a.y, rounding, thickness, col);
    }
    void AddCircleFilled(const ImVec2 &c, float radius, ImU32 col, int /*segments*/ = 0) {
        ::gfx::fill_circle(c.x, c.y, radius, col);
    }
    void AddCircle(const ImVec2 &c, float radius, ImU32 col, int /*segments*/ = 0,
                   float thickness = 1.0f) {
        ::gfx::stroke_circle(c.x, c.y, radius, thickness, col);
    }
    void AddTriangleFilled(const ImVec2 &a, const ImVec2 &b, const ImVec2 &c, ImU32 col) {
        ::gfx::fill_tri(a.x, a.y, b.x, b.y, c.x, c.y, col);
    }
    void AddLine(const ImVec2 &a, const ImVec2 &b, ImU32 col, float thickness = 1.0f) {
        ::gfx::line(a.x, a.y, b.x, b.y, thickness, col);
    }
    void PushClipRect(const ImVec2 &a, const ImVec2 &b, bool /*intersect*/ = false) {
        ::gfx::push_clip(a.x, a.y, b.x - a.x, b.y - a.y);
    }
    void PopClipRect() { ::gfx::pop_clip(); }

    // Minimal path API (only the arc/stroke used by the spinner). Points are
    // accumulated then stroked as a connected polyline.
    ImVec2 _path[128];
    int _path_n = 0;
    void PathClear() { _path_n = 0; }
    void PathArcTo(const ImVec2 &c, float r, float a_min, float a_max, int segments = 10) {
        if (segments < 1) segments = 1;
        for (int i = 0; i <= segments; i++) {
            float a = a_min + (a_max - a_min) * (float)i / (float)segments;
            if (_path_n < 128) _path[_path_n++] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
        }
    }
    void PathStroke(ImU32 col, int /*flags*/ = 0, float thickness = 1.0f) {
        for (int i = 0; i + 1 < _path_n; i++)
            ::gfx::line(_path[i].x, _path[i].y, _path[i + 1].x, _path[i + 1].y, thickness, col);
        _path_n = 0;
    }
};

// --------------------------------------------------------------------- io/ctx
struct ImGuiIO {
    const char *IniFilename = nullptr;
    const char *LogFilename = nullptr;
    ImVec2 DisplaySize;
    int BackendFlags = 0;
    const char *BackendRendererName = nullptr;
    float DeltaTime = 1.0f / 60.0f;
    ImFontAtlas *Fonts = nullptr;
};

// Opaque draw data; the Seed7 path presents the canvas itself, so this is unused.
struct ImDrawData {};

namespace ImGui {
void CreateContext();
void DestroyContext();
void *GetCurrentContext();
ImGuiIO &GetIO();
ImDrawList *GetBackgroundDrawList();
void NewFrame();
void Render();
ImDrawData *GetDrawData();
double GetTime();
}  // namespace ImGui
