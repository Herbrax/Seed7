#pragma once
// Seed7 2D renderer: a small, self-contained immediate-mode drawer that writes
// straight to a 32-bit RGBA canvas (the Switch framebuffer on device, a host
// buffer for tests). No ImGui. Text is baked per-size with stb_truetype, so
// every glyph is rasterised at exactly the pixel size it is drawn at -- crisp,
// never scaled.
#include <cstdint>
#include <cstddef>

namespace gfx {

// Bytes in memory are R,G,B,A (little-endian uint32 = R | G<<8 | B<<16 | A<<24),
// which is also what the Switch framebuffer expects, so palette constants port
// 1:1 from the old IM_COL32 values.
using Color = std::uint32_t;
inline constexpr Color rgba(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a = 255) {
    return (r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16) | ((a & 0xFF) << 24);
}

struct Canvas {
    Color *px = nullptr;
    int w = 0, h = 0, stride = 0;  // stride in pixels
};

enum FontId { FONT_REGULAR = 0, FONT_BOLD = 1, FONT_MONO = 2, FONT_COUNT = 3 };

// One-time: hand over the three embedded TTF blobs (not copied; must stay alive).
bool init_fonts(const unsigned char *reg, int reg_len,
                const unsigned char *bold, int bold_len,
                const unsigned char *mono, int mono_len);

// Per-frame: bind the target the primitives draw into. `scale` maps the UI's
// logical 1920x1080 coordinate space onto the physical framebuffer, so on a
// 1280x720 handheld panel we draw a native 720p image (scale 0.6667) with glyphs
// baked at their true displayed pixel size -- no hardware downscale, so crisp.
// Measurement helpers (text_w/line_h/ascent) stay in LOGICAL units for layout.
void begin(const Canvas &c, float scale = 1.0f);

// Scissor stack (intersecting).
void push_clip(float x, float y, float w, float h);
void pop_clip();

// Filled / stroked primitives. Rounded + circular shapes are anti-aliased via a
// signed-distance coverage; axis-aligned fills are exact.
void fill_rect(float x, float y, float w, float h, Color col);
void rounded_rect(float x, float y, float w, float h, float r, Color col);
void stroke_rounded_rect(float x, float y, float w, float h, float r, float thickness, Color col);
void fill_circle(float cx, float cy, float radius, Color col);
void stroke_circle(float cx, float cy, float radius, float thickness, Color col);
void line(float x0, float y0, float x1, float y1, float thickness, Color col);
void fill_tri(float ax, float ay, float bx, float by, float cx, float cy, Color col);

// Blit a PREMULTIPLIED-alpha RGBA image (row-major, R|G<<8|B<<16|A<<24) into the
// logical rect (x,y,w,h): bilinearly sampled, scaled by the active scale, and
// alpha-composited over the canvas. Use for the logo mark.
void blit_rgba(float x, float y, float w, float h, const Color *src, int sw, int sh);

// Text. y is the TOP of the line box (as the old ImGui AddText calls assumed);
// the baseline is derived from the font ascent. Returns advance width.
float text(int font, float size, float x, float y, Color col, const char *s, const char *end = nullptr);
float text_w(int font, float size, const char *s, const char *end = nullptr);
float line_h(int font, float size);   // full line height for a size
float ascent(int font, float size);   // top-of-box -> baseline

// Tight ink bounding box of a string, in LOGICAL units relative to the draw
// origin (pen x grows right from 0; y measured down from the top of the line
// box). Use (x0+x1)/2, (y0+y1)/2 to centre on the actual glyph ink rather than
// the em box -- the em box has empty ascender/descender slack that makes capital
// letters look off-centre in a circle. Empty string -> all zeros.
void text_ink_box(int font, float size, const char *s,
                  float *x0, float *y0, float *x1, float *y1);

}  // namespace gfx
