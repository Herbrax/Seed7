// Seed7 2D renderer implementation. Software, 32-bit RGBA, stb_truetype fonts.
#include "gfx.h"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <unordered_map>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

namespace gfx {
namespace {

// ---------------------------------------------------------------- canvas/clip
Canvas g_cv;
// Logical->physical scale. Drawing primitives multiply their coords/sizes by
// this; measurement helpers do not (layout stays in logical 1920x1080 space).
float g_scale = 1.0f;

struct ClipRect { int x0, y0, x1, y1; };
ClipRect g_clip{0, 0, 0, 0};
ClipRect g_clip_stack[32];
int g_clip_sp = 0;

inline int imax(int a, int b) { return a > b ? a : b; }
inline int imin(int a, int b) { return a < b ? a : b; }
inline float fclampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

inline void blend_px(Color *dst, Color src, unsigned cov /*0..255*/) {
    unsigned sa = ((src >> 24) & 0xFF) * cov / 255u;
    if (!sa) return;
    unsigned ia = 255u - sa;
    if (sa == 255u) { *dst = (src & 0x00FFFFFFu) | 0xFF000000u; return; }
    unsigned d = *dst;
    unsigned sr = src & 0xFF, sg = (src >> 8) & 0xFF, sb = (src >> 16) & 0xFF;
    unsigned dr = d & 0xFF, dg = (d >> 8) & 0xFF, db = (d >> 16) & 0xFF;
    unsigned r = (sr * sa + dr * ia + 127) / 255;
    unsigned g = (sg * sa + dg * ia + 127) / 255;
    unsigned b = (sb * sa + db * ia + 127) / 255;
    *dst = r | (g << 8) | (b << 16) | 0xFF000000u;
}

inline void put(int x, int y, Color col, unsigned cov) {
    if (x < g_clip.x0 || x >= g_clip.x1 || y < g_clip.y0 || y >= g_clip.y1) return;
    blend_px(g_cv.px + (size_t)y * g_cv.stride + x, col, cov);
}

// solid axis-aligned fill, clipped
void solid_rect(int x0, int y0, int x1, int y1, Color col) {
    x0 = imax(x0, g_clip.x0); y0 = imax(y0, g_clip.y0);
    x1 = imin(x1, g_clip.x1); y1 = imin(y1, g_clip.y1);
    if (x0 >= x1 || y0 >= y1) return;
    unsigned a = (col >> 24) & 0xFF;
    for (int y = y0; y < y1; y++) {
        Color *row = g_cv.px + (size_t)y * g_cv.stride;
        if (a == 255) {
            Color v = (col & 0x00FFFFFFu) | 0xFF000000u;
            for (int x = x0; x < x1; x++) row[x] = v;
        } else {
            for (int x = x0; x < x1; x++) blend_px(row + x, col, 255);
        }
    }
}

// signed distance to a rounded rect centred at (0,0), half-extents he, radius r
inline float sd_round(float px, float py, float hex, float hey, float r) {
    float qx = std::fabs(px) - hex + r;
    float qy = std::fabs(py) - hey + r;
    float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0;
    float mx = qx > qy ? qx : qy;
    return (mx < 0 ? mx : 0) + std::sqrt(ax * ax + ay * ay) - r;
}

// ------------------------------------------------------------------- fonts
struct Font {
    stbtt_fontinfo info;
    bool ok = false;
};
Font g_fonts[FONT_COUNT];

struct Glyph {
    unsigned char *bmp = nullptr;
    int w = 0, h = 0, xoff = 0, yoff = 0;
    float adv = 0;
};
std::unordered_map<std::uint64_t, Glyph> g_glyphs;

inline std::uint64_t gkey(int font, int cp, int sz) {
    return ((std::uint64_t)font << 56) | ((std::uint64_t)(unsigned)sz << 32) | (std::uint32_t)cp;
}

const Glyph &get_glyph(int font, int cp, int sz) {
    std::uint64_t k = gkey(font, cp, sz);
    auto it = g_glyphs.find(k);
    if (it != g_glyphs.end()) return it->second;
    Glyph g;
    Font &f = g_fonts[font];
    if (f.ok) {
        float scale = stbtt_ScaleForPixelHeight(&f.info, (float)sz);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f.info, cp, &adv, &lsb);
        g.adv = adv * scale;
        g.bmp = stbtt_GetCodepointBitmap(&f.info, scale, scale, cp, &g.w, &g.h, &g.xoff, &g.yoff);
    }
    auto res = g_glyphs.emplace(k, g);
    return res.first->second;
}

// UTF-8 -> codepoint; advances *s past the character.
int next_cp(const char **s, const char *end) {
    const unsigned char *p = (const unsigned char *)*s;
    if ((const char *)p >= end) return 0;
    int cp;
    if (p[0] < 0x80) { cp = p[0]; p += 1; }
    else if ((p[0] & 0xE0) == 0xC0 && (const char *)p + 1 < end) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
    else if ((p[0] & 0xF0) == 0xE0 && (const char *)p + 2 < end) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
    else if ((p[0] & 0xF8) == 0xF0 && (const char *)p + 3 < end) { cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); p += 4; }
    else { cp = p[0]; p += 1; }
    *s = (const char *)p;
    return cp;
}

}  // namespace

// ------------------------------------------------------------------- public
bool init_fonts(const unsigned char *reg, int reg_len,
                const unsigned char *bold, int bold_len,
                const unsigned char *mono, int mono_len) {
    const unsigned char *data[3] = {reg, bold, mono};
    (void)reg_len; (void)bold_len; (void)mono_len;
    bool ok = true;
    for (int i = 0; i < FONT_COUNT; i++) {
        int off = stbtt_GetFontOffsetForIndex(data[i], 0);
        g_fonts[i].ok = stbtt_InitFont(&g_fonts[i].info, data[i], off) != 0;
        ok = ok && g_fonts[i].ok;
    }
    return ok;
}

void begin(const Canvas &c, float scale) {
    g_cv = c;
    g_scale = scale > 0 ? scale : 1.0f;
    g_clip = {0, 0, c.w, c.h};
    g_clip_sp = 0;
}

void push_clip(float x, float y, float w, float h) {
    x *= g_scale; y *= g_scale; w *= g_scale; h *= g_scale;
    g_clip_stack[g_clip_sp++] = g_clip;
    int x0 = imax(g_clip.x0, (int)std::floor(x));
    int y0 = imax(g_clip.y0, (int)std::floor(y));
    int x1 = imin(g_clip.x1, (int)std::ceil(x + w));
    int y1 = imin(g_clip.y1, (int)std::ceil(y + h));
    g_clip = {x0, y0, imax(x0, x1), imax(y0, y1)};
}

void pop_clip() {
    if (g_clip_sp > 0) g_clip = g_clip_stack[--g_clip_sp];
}

void fill_rect(float x, float y, float w, float h, Color col) {
    x *= g_scale; y *= g_scale; w *= g_scale; h *= g_scale;
    solid_rect((int)std::lround(x), (int)std::lround(y),
               (int)std::lround(x + w), (int)std::lround(y + h), col);
}

void rounded_rect(float x, float y, float w, float h, float r, Color col) {
    x *= g_scale; y *= g_scale; w *= g_scale; h *= g_scale; r *= g_scale;
    if (r < 0.5f) {
        solid_rect((int)std::lround(x), (int)std::lround(y),
                   (int)std::lround(x + w), (int)std::lround(y + h), col);
        return;
    }
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    // solid interior cross, exact
    solid_rect((int)std::lround(x), (int)std::lround(y + r), (int)std::lround(x + w), (int)std::lround(y + h - r), col);
    solid_rect((int)std::lround(x + r), (int)std::lround(y), (int)std::lround(x + w - r), (int)std::lround(y + r), col);
    solid_rect((int)std::lround(x + r), (int)std::lround(y + h - r), (int)std::lround(x + w - r), (int)std::lround(y + h), col);
    // four AA corners (quarter discs)
    struct Corner { float cx, cy; int bx, by; } cs[4] = {
        {x + r,     y + r,     (int)std::floor(x),         (int)std::floor(y)},
        {x + w - r, y + r,     (int)std::floor(x + w - r), (int)std::floor(y)},
        {x + r,     y + h - r, (int)std::floor(x),         (int)std::floor(y + h - r)},
        {x + w - r, y + h - r, (int)std::floor(x + w - r), (int)std::floor(y + h - r)},
    };
    for (auto &c : cs) {
        for (int yy = c.by; yy < c.by + (int)std::ceil(r) + 1; yy++)
            for (int xx = c.bx; xx < c.bx + (int)std::ceil(r) + 1; xx++) {
                float d = std::sqrt((xx + 0.5f - c.cx) * (xx + 0.5f - c.cx) + (yy + 0.5f - c.cy) * (yy + 0.5f - c.cy)) - r;
                float cov = fclampf(0.5f - d, 0.0f, 1.0f);
                if (cov > 0) put(xx, yy, col, (unsigned)(cov * 255.0f + 0.5f));
            }
    }
}

void stroke_rounded_rect(float x, float y, float w, float h, float r, float th, Color col) {
    x *= g_scale; y *= g_scale; w *= g_scale; h *= g_scale; r *= g_scale; th *= g_scale;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    float cx = x + w * 0.5f, cy = y + h * 0.5f, hex = w * 0.5f, hey = h * 0.5f;
    int x0 = (int)std::floor(x - 1), y0 = (int)std::floor(y - 1);
    int x1 = (int)std::ceil(x + w + 1), y1 = (int)std::ceil(y + h + 1);
    float inner = th * 0.5f + 1.0f;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float d = sd_round(xx + 0.5f - cx, yy + 0.5f - cy, hex, hey, r);
            if (d < -inner) continue;  // deep inside: skip
            float cov = fclampf(0.5f - (std::fabs(d) - th * 0.5f), 0.0f, 1.0f);
            if (cov > 0) put(xx, yy, col, (unsigned)(cov * 255.0f + 0.5f));
        }
}

void fill_circle(float cx, float cy, float rad, Color col) {
    cx *= g_scale; cy *= g_scale; rad *= g_scale;
    int x0 = (int)std::floor(cx - rad - 1), y0 = (int)std::floor(cy - rad - 1);
    int x1 = (int)std::ceil(cx + rad + 1), y1 = (int)std::ceil(cy + rad + 1);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float d = std::sqrt((xx + 0.5f - cx) * (xx + 0.5f - cx) + (yy + 0.5f - cy) * (yy + 0.5f - cy)) - rad;
            float cov = fclampf(0.5f - d, 0.0f, 1.0f);
            if (cov > 0) put(xx, yy, col, (unsigned)(cov * 255.0f + 0.5f));
        }
}

void stroke_circle(float cx, float cy, float rad, float th, Color col) {
    cx *= g_scale; cy *= g_scale; rad *= g_scale; th *= g_scale;
    int x0 = (int)std::floor(cx - rad - th), y0 = (int)std::floor(cy - rad - th);
    int x1 = (int)std::ceil(cx + rad + th), y1 = (int)std::ceil(cy + rad + th);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float d = std::sqrt((xx + 0.5f - cx) * (xx + 0.5f - cx) + (yy + 0.5f - cy) * (yy + 0.5f - cy)) - rad;
            float cov = fclampf(0.5f - (std::fabs(d) - th * 0.5f), 0.0f, 1.0f);
            if (cov > 0) put(xx, yy, col, (unsigned)(cov * 255.0f + 0.5f));
        }
}

void line(float x0, float y0, float x1, float y1, float th, Color col) {
    x0 *= g_scale; y0 *= g_scale; x1 *= g_scale; y1 *= g_scale; th *= g_scale;
    float minx = std::fmin(x0, x1) - th, maxx = std::fmax(x0, x1) + th;
    float miny = std::fmin(y0, y1) - th, maxy = std::fmax(y0, y1) + th;
    float dx = x1 - x0, dy = y1 - y0;
    float len2 = dx * dx + dy * dy;
    for (int yy = (int)std::floor(miny); yy < (int)std::ceil(maxy); yy++)
        for (int xx = (int)std::floor(minx); xx < (int)std::ceil(maxx); xx++) {
            float px = xx + 0.5f - x0, py = yy + 0.5f - y0;
            float t = len2 > 0 ? fclampf((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            float ex = px - dx * t, ey = py - dy * t;
            float d = std::sqrt(ex * ex + ey * ey) - th * 0.5f;
            float cov = fclampf(0.5f - d, 0.0f, 1.0f);
            if (cov > 0) put(xx, yy, col, (unsigned)(cov * 255.0f + 0.5f));
        }
}

void fill_tri(float ax, float ay, float bx, float by, float cx, float cy, Color col) {
    ax *= g_scale; ay *= g_scale; bx *= g_scale; by *= g_scale; cx *= g_scale; cy *= g_scale;
    int x0 = (int)std::floor(std::fmin(ax, std::fmin(bx, cx)));
    int y0 = (int)std::floor(std::fmin(ay, std::fmin(by, cy)));
    int x1 = (int)std::ceil(std::fmax(ax, std::fmax(bx, cx)));
    int y1 = (int)std::ceil(std::fmax(ay, std::fmax(by, cy)));
    float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (std::fabs(area) < 1e-5f) return;
    float inv = 1.0f / area;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float px = xx + 0.5f, py = yy + 0.5f;
            float w0 = ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) * inv;
            float w1 = ((cx - bx) * (py - by) - (cy - by) * (px - bx)) * inv;
            float w2 = 1.0f - w0 - w1;
            // tolerate hairline edges with a tiny negative bias
            if (w0 >= -0.02f && w1 >= -0.02f && w2 >= -0.02f) put(xx, yy, col, 255);
        }
}

namespace {
// Bilinear blend of four premultiplied texels.
inline Color bilerp_px(Color a, Color b, Color c, Color d, float fx, float fy) {
    float w00 = (1 - fx) * (1 - fy), w01 = fx * (1 - fy), w10 = (1 - fx) * fy, w11 = fx * fy;
    float r = (a & 0xFF) * w00 + (b & 0xFF) * w01 + (c & 0xFF) * w10 + (d & 0xFF) * w11;
    float g = ((a >> 8) & 0xFF) * w00 + ((b >> 8) & 0xFF) * w01 + ((c >> 8) & 0xFF) * w10 + ((d >> 8) & 0xFF) * w11;
    float bl = ((a >> 16) & 0xFF) * w00 + ((b >> 16) & 0xFF) * w01 + ((c >> 16) & 0xFF) * w10 + ((d >> 16) & 0xFF) * w11;
    float al = ((a >> 24) & 0xFF) * w00 + ((b >> 24) & 0xFF) * w01 + ((c >> 24) & 0xFF) * w10 + ((d >> 24) & 0xFF) * w11;
    return (Color)(r + 0.5f) | ((Color)(g + 0.5f) << 8) | ((Color)(bl + 0.5f) << 16) | ((Color)(al + 0.5f) << 24);
}
}  // namespace

void blit_rgba(float x, float y, float w, float h, const Color *src, int sw, int sh) {
    if (!src || sw <= 0 || sh <= 0 || w <= 0 || h <= 0) return;
    x *= g_scale; y *= g_scale; w *= g_scale; h *= g_scale;
    int X0 = imax((int)std::floor(x), g_clip.x0);
    int Y0 = imax((int)std::floor(y), g_clip.y0);
    int X1 = imin((int)std::ceil(x + w), g_clip.x1);
    int Y1 = imin((int)std::ceil(y + h), g_clip.y1);
    if (X0 >= X1 || Y0 >= Y1) return;
    for (int py = Y0; py < Y1; py++) {
        float v = ((py + 0.5f - y) / h) * sh - 0.5f;
        int vy = (int)std::floor(v);
        float fy = v - vy;
        int vy0 = vy < 0 ? 0 : (vy >= sh ? sh - 1 : vy);
        int vy1 = (vy + 1) < 0 ? 0 : ((vy + 1) >= sh ? sh - 1 : vy + 1);
        Color *drow = g_cv.px + (size_t)py * g_cv.stride;
        for (int px = X0; px < X1; px++) {
            float u = ((px + 0.5f - x) / w) * sw - 0.5f;
            int vx = (int)std::floor(u);
            float fx = u - vx;
            int vx0 = vx < 0 ? 0 : (vx >= sw ? sw - 1 : vx);
            int vx1 = (vx + 1) < 0 ? 0 : ((vx + 1) >= sw ? sw - 1 : vx + 1);
            Color s = bilerp_px(src[vy0 * sw + vx0], src[vy0 * sw + vx1],
                                src[vy1 * sw + vx0], src[vy1 * sw + vx1], fx, fy);
            unsigned sa = (s >> 24) & 0xFF;
            if (!sa) continue;
            unsigned ia = 255u - sa;
            Color dst = drow[px];
            unsigned r = (s & 0xFF) + ((dst & 0xFF) * ia + 127) / 255;
            unsigned g = ((s >> 8) & 0xFF) + (((dst >> 8) & 0xFF) * ia + 127) / 255;
            unsigned b = ((s >> 16) & 0xFF) + (((dst >> 16) & 0xFF) * ia + 127) / 255;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            drow[px] = r | (g << 8) | (b << 16) | 0xFF000000u;
        }
    }
}

float ascent(int font, float size) {
    if (font < 0 || font >= FONT_COUNT || !g_fonts[font].ok) return size;
    int sz = (int)std::lround(size);
    float scale = stbtt_ScaleForPixelHeight(&g_fonts[font].info, (float)sz);
    int a, d, lg;
    stbtt_GetFontVMetrics(&g_fonts[font].info, &a, &d, &lg);
    return a * scale;
}

float line_h(int font, float size) { (void)font; return size; }

float text(int font, float size, float x, float y, Color col, const char *s, const char *end) {
    if (font < 0 || font >= FONT_COUNT || !g_fonts[font].ok || !s) return 0;
    if (!end) end = s + std::strlen(s);
    // Bake and place at the physical (scaled) pixel size for crisp glyphs.
    float ssize = size * g_scale;
    float sx = x * g_scale, sy = y * g_scale;
    int sz = (int)std::lround(ssize);
    float base = sy + ascent(font, ssize);
    float pen = sx;
    int prev = 0;
    float scale = stbtt_ScaleForPixelHeight(&g_fonts[font].info, (float)sz);
    while (s < end) {
        int cp = next_cp(&s, end);
        if (!cp) break;
        if (prev) pen += stbtt_GetCodepointKernAdvance(&g_fonts[font].info, prev, cp) * scale;
        const Glyph &g = get_glyph(font, cp, sz);
        if (g.bmp && g.w > 0 && g.h > 0) {
            int gx = (int)std::lround(pen) + g.xoff;
            int gy = (int)std::lround(base) + g.yoff;
            for (int j = 0; j < g.h; j++) {
                int dy = gy + j;
                if (dy < g_clip.y0 || dy >= g_clip.y1) continue;
                const unsigned char *srow = g.bmp + (size_t)j * g.w;
                for (int i = 0; i < g.w; i++) {
                    unsigned a = srow[i];
                    if (a) put(gx + i, dy, col, a);
                }
            }
        }
        pen += g.adv;
        prev = cp;
    }
    return (pen - sx) / g_scale;  // logical advance
}

void text_ink_box(int font, float size, const char *s,
                  float *ox0, float *oy0, float *ox1, float *oy1) {
    float X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    bool any = false;
    if (font >= 0 && font < FONT_COUNT && g_fonts[font].ok && s) {
        const char *end = s + std::strlen(s);
        int sz = (int)std::lround(size);
        float sc = stbtt_ScaleForPixelHeight(&g_fonts[font].info, (float)sz);
        float asc = ascent(font, size);  // top-of-box -> baseline, logical
        float pen = 0;
        int prev = 0;
        while (s < end) {
            int cp = next_cp(&s, end);
            if (!cp) break;
            if (prev) pen += stbtt_GetCodepointKernAdvance(&g_fonts[font].info, prev, cp) * sc;
            int bx0, by0, bx1, by1;  // note: codepoint comes BEFORE scale here
            stbtt_GetCodepointBitmapBox(&g_fonts[font].info, cp, sc, sc, &bx0, &by0, &bx1, &by1);
            if (bx1 > bx0 && by1 > by0) {
                float gx0 = pen + bx0, gx1 = pen + bx1;  // by* are baseline-relative
                float gy0 = asc + by0, gy1 = asc + by1;  // -> top-of-box relative
                if (!any) { X0 = gx0; Y0 = gy0; X1 = gx1; Y1 = gy1; any = true; }
                else {
                    if (gx0 < X0) X0 = gx0;
                    if (gy0 < Y0) Y0 = gy0;
                    if (gx1 > X1) X1 = gx1;
                    if (gy1 > Y1) Y1 = gy1;
                }
            }
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&g_fonts[font].info, cp, &adv, &lsb);
            pen += adv * sc;
            prev = cp;
        }
    }
    if (ox0) *ox0 = X0;
    if (oy0) *oy0 = Y0;
    if (ox1) *ox1 = X1;
    if (oy1) *oy1 = Y1;
}

float text_w(int font, float size, const char *s, const char *end) {
    if (font < 0 || font >= FONT_COUNT || !g_fonts[font].ok || !s) return 0;
    if (!end) end = s + std::strlen(s);
    int sz = (int)std::lround(size);
    float scale = stbtt_ScaleForPixelHeight(&g_fonts[font].info, (float)sz);
    float pen = 0;
    int prev = 0;
    while (s < end) {
        int cp = next_cp(&s, end);
        if (!cp) break;
        if (prev) pen += stbtt_GetCodepointKernAdvance(&g_fonts[font].info, prev, cp) * scale;
        pen += get_glyph(font, cp, sz).adv;
        prev = cp;
    }
    return pen;
}

}  // namespace gfx
