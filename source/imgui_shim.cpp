// Seed7 ImGui-compatibility shim implementation (see include/imgui_compat.h).
//
// Backs the minimal ImGui surface the UI uses with the Seed7 renderer. Drawing
// is immediate: GetBackgroundDrawList() hands back one list whose Add* calls
// paint straight into whatever canvas gfx is currently bound to. The frame hooks
// (NewFrame/Render) are no-ops here -- ui.cpp's frame_begin/frame_end own the
// canvas bind, clear and present -- so this file only wires fonts, the IO block,
// and the clock.
#include <switch.h>

#include "imgui_compat.h"

namespace {
ImGuiIO g_io;
ImFontAtlas g_atlas;
ImDrawList g_draw;
ImFont g_fonts[gfx::FONT_COUNT];
bool g_ctx = false;

// TTF blobs captured as the three fonts are registered, handed to gfx together.
struct Pending {
    const unsigned char *data = nullptr;
    int len = 0;
};
Pending g_pending[gfx::FONT_COUNT];
int g_registered = 0;
}  // namespace

ImFont *ImFontAtlas::AddFontFromMemoryTTF(void *data, int len, float /*size_px*/,
                                          const ImFontConfig * /*cfg*/) {
    if (g_registered >= gfx::FONT_COUNT) return nullptr;
    int slot = g_registered++;
    g_fonts[slot].id = slot;  // 0 regular, 1 bold, 2 mono -- matches gfx::FontId
    g_pending[slot] = {(const unsigned char *)data, len};
    // Once all three are in, bake-ready the renderer. gfx bakes glyphs lazily per
    // pixel size, so the nominal size passed here is irrelevant.
    if (g_registered == gfx::FONT_COUNT) {
        if (!gfx::init_fonts(g_pending[0].data, g_pending[0].len,
                             g_pending[1].data, g_pending[1].len,
                             g_pending[2].data, g_pending[2].len)) {
            return nullptr;
        }
    }
    return &g_fonts[slot];
}

namespace ImGui {

void CreateContext() {
    g_ctx = true;
    g_io = ImGuiIO{};
    g_io.Fonts = &g_atlas;
    g_registered = 0;
}

void DestroyContext() { g_ctx = false; }

void *GetCurrentContext() { return g_ctx ? (void *)&g_io : nullptr; }

ImGuiIO &GetIO() { return g_io; }

ImDrawList *GetBackgroundDrawList() { return &g_draw; }

void NewFrame() {}
void Render() {}
ImDrawData *GetDrawData() { return nullptr; }

double GetTime() { return (double)armTicksToNs(armGetSystemTick()) / 1.0e9; }

}  // namespace ImGui
