/* ui.h - tiny software renderer for the launcher: premultiplied BGRA canvas, anti-aliased rounded rectangles,
 * gradients and GDI-rasterised text blended with any colour/alpha (so the window can sit on an acrylic backdrop). */
#pragma once
#include <windows.h>
#include <stdint.h>
#include <math.h>

typedef struct { int w, h; uint32_t *px; HBITMAP bmp; HDC dc; void *mask_bits; HBITMAP mask_bmp; HDC mask_dc; int mw, mh; } Canvas;
#define ARGB(a, r, g, b) (((uint32_t)(a) << 24) | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

static void cv_resize(Canvas *c, HDC ref, int w, int h) {
    if (c->bmp && c->w == w && c->h == h) return;
    if (c->bmp) { DeleteObject(c->bmp); DeleteDC(c->dc); }
    BITMAPINFO bi; ZeroMemory(&bi, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    c->dc = CreateCompatibleDC(ref); c->bmp = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, (void **)&c->px, NULL, 0); SelectObject(c->dc, c->bmp);
    c->w = w; c->h = h;
    if (c->mask_bmp) { DeleteObject(c->mask_bmp); DeleteDC(c->mask_dc); }
    c->mw = w; c->mh = h; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    c->mask_dc = CreateCompatibleDC(ref); c->mask_bmp = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, &c->mask_bits, NULL, 0); SelectObject(c->mask_dc, c->mask_bmp);
    SetBkMode(c->mask_dc, TRANSPARENT); SetTextColor(c->mask_dc, RGB(255, 255, 255));
}
static inline void blend_px(uint32_t *d, uint32_t col, unsigned cov) {   /* col: straight ARGB, cov 0..255 */
    unsigned a = ((col >> 24) * cov + 127) / 255; if (!a) return;
    unsigned r = (col >> 16) & 255, g = (col >> 8) & 255, b = col & 255;
    unsigned pr = r * a / 255, pg = g * a / 255, pb = b * a / 255, ia = 255 - a;
    uint32_t o = *d;
    unsigned oa = o >> 24, orr = (o >> 16) & 255, og = (o >> 8) & 255, ob = o & 255;
    *d = ARGB(a + oa * ia / 255, pr + orr * ia / 255, pg + og * ia / 255, pb + ob * ia / 255);
}
static void cv_clear(Canvas *c, uint32_t premul) { for (int i = 0; i < c->w * c->h; i++) c->px[i] = premul; }
/* anti-aliased rounded rectangle (radius r), optional vertical gradient top->bottom */
static void cv_round(Canvas *c, float x, float y, float w, float h, float r, uint32_t top, uint32_t bot) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++) {
        float t = h > 1 ? ((py + 0.5f) - y) / h : 0; if (t < 0) t = 0; if (t > 1) t = 1;
        uint32_t col = top;
        if (top != bot) {
            int ca = (int)((top >> 24) + (((int)(bot >> 24)) - (int)(top >> 24)) * t), cr = (int)(((top >> 16) & 255) + ((int)((bot >> 16) & 255) - (int)((top >> 16) & 255)) * t);
            int cg = (int)(((top >> 8) & 255) + ((int)((bot >> 8) & 255) - (int)((top >> 8) & 255)) * t), cb = (int)((top & 255) + ((int)(bot & 255) - (int)(top & 255)) * t);
            col = ARGB(ca, cr, cg, cb);
        }
        for (int px = x0; px < x1; px++) {
            float cx = px + 0.5f, cy = py + 0.5f, dx = 0, dy = 0;
            if (cx < x + r) dx = x + r - cx; else if (cx > x + w - r) dx = cx - (x + w - r);
            if (cy < y + r) dy = y + r - cy; else if (cy > y + h - r) dy = cy - (y + h - r);
            float cov;
            if (dx > 0 && dy > 0) { float d = sqrtf(dx * dx + dy * dy); cov = r + 0.5f - d; }
            else { float ex = fminf(cx - x, x + w - cx), ey = fminf(cy - y, y + h - cy); cov = fminf(ex, ey) + 0.5f; }
            if (cov <= 0) continue; if (cov > 1) cov = 1;
            blend_px(&c->px[py * c->w + px], col, (unsigned)(cov * 255));
        }
    }
}
static void cv_rect(Canvas *c, float x, float y, float w, float h, uint32_t col) { cv_round(c, x, y, w, h, 0, col, col); }
/* outline of a rounded rectangle, thickness t */
static void cv_round_outline(Canvas *c, float x, float y, float w, float h, float r, float t, uint32_t col) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
        float cx = px + 0.5f, cy = py + 0.5f, dx = 0, dy = 0;
        if (cx < x + r) dx = x + r - cx; else if (cx > x + w - r) dx = cx - (x + w - r);
        if (cy < y + r) dy = y + r - cy; else if (cy > y + h - r) dy = cy - (y + h - r);
        float din;   /* distance inside the shape's edge */
        if (dx > 0 && dy > 0) din = r - sqrtf(dx * dx + dy * dy); else din = fminf(fminf(cx - x, x + w - cx), fminf(cy - y, y + h - cy));
        float cov = fminf(din + 0.5f, t + 0.5f - din); if (cov <= 0) continue; if (cov > 1) cov = 1;
        blend_px(&c->px[py * c->w + px], col, (unsigned)(cov * 255));
    }
}
/* text: rasterised by GDI into the mask (white on black, grayscale AA), blended in colour. align 0 left 1 centre 2 right */
static SIZE cv_text_size(Canvas *c, HFONT f, const wchar_t *s) { SIZE sz = { 0, 0 }; HGDIOBJ o = SelectObject(c->mask_dc, f); GetTextExtentPoint32W(c->mask_dc, s, (int)wcslen(s), &sz); SelectObject(c->mask_dc, o); return sz; }
static void cv_text(Canvas *c, HFONT f, const wchar_t *s, int x, int y, uint32_t col, int align) {
    SIZE sz = cv_text_size(c, f, s);
    if (align == 1) x -= sz.cx / 2; else if (align == 2) x -= sz.cx;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + sz.cx + 2, y1 = y + sz.cy + 2; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    if (x1 <= x0 || y1 <= y0) return;
    uint32_t *m = (uint32_t *)c->mask_bits;
    for (int py = y0; py < y1; py++) memset(&m[py * c->mw + x0], 0, (size_t)(x1 - x0) * 4);
    HGDIOBJ o = SelectObject(c->mask_dc, f); TextOutW(c->mask_dc, x, y, s, (int)wcslen(s)); SelectObject(c->mask_dc, o); GdiFlush();
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) { unsigned cov = (m[py * c->mw + px] >> 8) & 255; if (cov) blend_px(&c->px[py * c->w + px], col, cov); }
}

/* ---- additions for the glass layout ---- */
/* coverage of pixel centre (cx,cy) by a rounded rectangle, 0..1 */
static inline float rr_cov(float cx, float cy, float x, float y, float w, float h, float r) {
    float dx = 0, dy = 0;
    if (cx < x + r) dx = x + r - cx; else if (cx > x + w - r) dx = cx - (x + w - r);
    if (cy < y + r) dy = y + r - cy; else if (cy > y + h - r) dy = cy - (y + h - r);
    float cov;
    if (dx > 0 && dy > 0) cov = r + 0.5f - sqrtf(dx * dx + dy * dy);
    else cov = fminf(fminf(cx - x, x + w - cx), fminf(cy - y, y + h - cy)) + 0.5f;
    return cov <= 0 ? 0 : cov > 1 ? 1 : cov;
}
static inline uint32_t lerp_argb(uint32_t a, uint32_t b, float t) {
    int ca = (int)((a >> 24) + ((int)(b >> 24) - (int)(a >> 24)) * t), cr = (int)(((a >> 16) & 255) + ((int)((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
    int cg = (int)(((a >> 8) & 255) + ((int)((b >> 8) & 255) - (int)((a >> 8) & 255)) * t), cb = (int)((a & 255) + ((int)(b & 255) - (int)(a & 255)) * t);
    return ARGB(ca, cr, cg, cb);
}
/* rounded rectangle with a horizontal (dir 1) or vertical (dir 0) gradient */
static __attribute__((unused)) void cv_fill(Canvas *c, float x, float y, float w, float h, float r, uint32_t c0, uint32_t c1, int dir) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
        float cov = rr_cov(px + 0.5f, py + 0.5f, x, y, w, h, r); if (cov <= 0) continue;
        float t = dir ? ((px + 0.5f) - x) / (w > 1 ? w : 1) : ((py + 0.5f) - y) / (h > 1 ? h : 1); if (t < 0) t = 0; if (t > 1) t = 1;
        blend_px(&c->px[py * c->w + px], c0 == c1 ? c0 : lerp_argb(c0, c1, t), (unsigned)(cov * 255));
    }
}
/* copy pixels of an opaque canvas-sized image into a rounded rectangle (frosted glass uses the blurred backdrop) */
static __attribute__((unused)) void cv_round_img(Canvas *c, float x, float y, float w, float h, float r, const uint32_t *src) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
        float cov = rr_cov(px + 0.5f, py + 0.5f, x, y, w, h, r); if (cov <= 0) continue;
        uint32_t s = src[py * c->w + px] | 0xff000000u;
        if (cov >= 1) c->px[py * c->w + px] = s; else blend_px(&c->px[py * c->w + px], s, (unsigned)(cov * 255));
    }
}
/* soft radial glow */
static void cv_glow(Canvas *c, float cx, float cy, float rx, float ry, uint32_t col) {
    int x0 = (int)(cx - rx), y0 = (int)(cy - ry), x1 = (int)(cx + rx) + 1, y1 = (int)(cy + ry) + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
        float dx = (px + 0.5f - cx) / rx, dy = (py + 0.5f - cy) / ry, d = dx * dx + dy * dy; if (d >= 1) continue;
        float k = (1 - d); k *= k; blend_px(&c->px[py * c->w + px], col, (unsigned)(k * 255));
    }
}
