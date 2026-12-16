#pragma once
#include "wire.h"
#include <string.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

// The WPE client supplies two complete pages. Scan intermediate frames out
// without another JS tick, layout, text rasterization or IPC on each refresh.
struct motion {
    uint8_t *previous;
    const uint8_t *wallpaper;
    uint64_t started;
    unsigned duration;
    int kind, valid, dragging, origin, dirty, reverse;
    double position, from;
};

static void start_motion(struct motion *m, const struct event *e, uint64_t now) {
    m->kind = e->a;
    m->duration = e->b * 1000;
    m->started = now;
    m->reverse = 0;
    m->position = m->from = 0;
    m->dragging = e->c > 0 && e->c <= HEIGHT/SCALE;
    m->origin = m->dragging ? e->c-1 : 0;
    m->dirty = 1;
}

// The two web pages stay fixed during the drag. Raw input positions are
// sampled once per display refresh, even if JS has no new frame to paint.
static void track_motion(struct motion *m, int y) {
    if (!m->dragging) return;
    int distance = m->kind == SHADE_DOWN ? y - m->origin : m->origin - y;
    int travel = m->kind == UNLOCK ? 320 : m->kind == APP_OUT ? 390 : HEIGHT/SCALE;
    double position = distance < 0 ? 0 : distance > travel ? 1 : (double)distance / travel;
    if (position != m->position) {
        m->dirty = 1;
        m->position = position;
    }
}

static void settle_motion(struct motion *m, int commit, uint64_t now) {
    if (!m->dragging) return;
    m->dragging = 0;
    m->reverse = !commit;
    m->from = m->position;
    m->started = now;
    double left = commit ? 1-m->from : m->from;
    m->duration = 65000 + (m->duration-65000)*left;
}

static int advance_motion(struct motion *m, uint64_t now) {
    m->dirty = 0;
    if (m->dragging) return 0;
    double t = (double)(now - m->started + 14500) / m->duration;
    if (t >= 1) t = 1;
    // Ease in on taps, carry an existing drag through its release.
    double tail = m->from > 0 ? (1-t)*(1-t) : (1-t)*(1-t)*(1+2*t);
    m->position = m->from*tail + (m->reverse ? 0 : 1-tail);
    return t >= 1;
}

static void blend(uint8_t *dst, const uint8_t *a, const uint8_t *b, unsigned amount) {
    if (!amount) { memcpy(dst, a, WIDTH*4); return; }
    if (amount >= 256) { memcpy(dst, b, WIDTH*4); return; }
#ifdef __aarch64__
    const uint8x8_t old = vdup_n_u8(256-amount), next = vdup_n_u8(amount);
    for (int x=0; x<WIDTH*4; x+=16) {
        uint8x16_t l = vld1q_u8(a+x), r = vld1q_u8(b+x);
        uint16x8_t lo = vmull_u8(vget_low_u8(l), old);
        uint16x8_t hi = vmull_u8(vget_high_u8(l), old);
        lo = vmlal_u8(lo, vget_low_u8(r), next);
        hi = vmlal_u8(hi, vget_high_u8(r), next);
        vst1q_u8(dst+x, vcombine_u8(vrshrn_n_u16(lo,8), vrshrn_n_u16(hi,8)));
    }
#else
    for (int x = 0; x < WIDTH*4; ++x)
        dst[x] = (a[x]*(256-amount) + b[x]*amount + 128) >> 8;
#endif
}

static int corner(int y, int radius) {
    if (y >= radius) return 0;
    int x = 0, limit = y*(2*radius-y);
    while ((x+1)*(x+1) <= limit) ++x;
    return radius-x;
}

static void dim(uint8_t *dst, const uint8_t *src, unsigned amount) {
    static const uint8_t black[WIDTH*4];
    blend(dst, src, black, amount);
}

// For unlock, keep the wallpaper at its original coordinates and move only
// the text and icons. Both pages and the background come from the same view.
static void unlock_row(uint8_t *dst, const uint8_t *wall, const uint8_t *page,
                       int y, double position) {
    int row = WIDTH*4;
    const uint8_t *base = wall+y*row;
    double split = y < HEIGHT/2 ? .47 : .31;
    int away = position < split;
    double visibility = away ? 1-position/split : (position-split)/(1-split);
    int shift = (int)((away ? 38 : -32)*SCALE*(1-visibility));
    int src_y = y+shift;
    if (src_y < 45*SCALE || src_y >= HEIGHT-24*SCALE) {
        memcpy(dst, base, row);
        return;
    }
    const uint8_t *source = page+src_y*row;
    const uint8_t *matte = wall+src_y*row;
    unsigned alpha = (unsigned)(256*visibility*visibility*(3-2*visibility)+.5);
    uint8_t layer[WIDTH*4];
#ifdef __aarch64__
    for (int x=0; x<row; x+=16) {
        uint8x16_t ink = vld1q_u8(source+x);
        uint32x4_t same = vceqq_u32(vreinterpretq_u32_u8(ink),
                                    vreinterpretq_u32_u8(vld1q_u8(matte+x)));
        vst1q_u8(layer+x, vbslq_u8(vreinterpretq_u8_u32(same), vld1q_u8(base+x), ink));
    }
#else
    for (int x=0; x<row; x+=4)
        memcpy(layer+x, memcmp(source+x, matte+x, 4) ? source+x : base+x, 4);
#endif
    blend(dst, base, layer, alpha);
}

// An opaque layer with a rounded leading edge. Only the exposed background
// is dimmed. Glyphs from different pages must never overlap.
static void sheet_row(uint8_t *dst, const uint8_t *layer, const uint8_t *behind,
                      int distance, int radius, unsigned shade) {
    if (distance < 0) {
        dim(dst, behind, shade);
        return;
    }
    int inset = corner(distance, radius)*4;
    if (inset) dim(dst, behind, shade);
    memcpy(dst+inset, layer+inset, WIDTH*4-2*inset);
}

// Only fixed-size rows, fixed effects and bounded timing cross the IPC boundary.
static void compose(const struct motion *m, struct frame *f, const uint8_t *next, double t) {
    const uint8_t *old = m->previous;
    const int row = WIDTH*4, bar = 45*SCALE, bottom = HEIGHT-24*SCALE;
    int rise = (int)(HEIGHT*t+.5), slide = HEIGHT-rise;
    unsigned fade = (unsigned)(256*t*t*(3-2*t)+.5);
    for (int y=0; y<HEIGHT; ++y) {
        uint8_t *dst = (uint8_t *)(f->pixels + y*f->stride);
        const uint8_t *a = old+y*row, *b = next+y*row;
        if (!m->kind || t >= 1) { memcpy(dst, b, row); continue; }
        if (t <= 0) { memcpy(dst, a, row); continue; }
        if (y < bar || y >= bottom) {
            unsigned bar_fade = fade;
            if (m->kind == SHADE_DOWN || m->kind == SHADE_UP ||
                m->kind == APP_IN || m->kind == APP_OUT) {
                int from_top = m->kind == SHADE_DOWN || m->kind == APP_OUT;
                int boundary = from_top ? rise : slide;
                int mix = (y < bar ? boundary : boundary-bottom)*256/(y < bar ? bar : HEIGHT-bottom);
                mix = mix < 0 ? 0 : mix > 256 ? 256 : mix;
                bar_fade = from_top ? mix : 256-mix;
            }
            blend(dst, a, b, bar_fade);
            continue;
        }
        switch (m->kind) {
        case SHADE_DOWN:
        case SHADE_UP: {
            int down = m->kind == SHADE_DOWN;
            int edge = down ? rise : slide;
            sheet_row(dst, down ? b : a, down ? a : b, edge-1-y, 23*SCALE, edge*96/HEIGHT);
            break;
        }
        case APP_IN:
        case APP_OUT: {
            int entering = m->kind == APP_IN;
            int top = entering ? slide : rise;
            int src_y = y-top > bar ? y-top : bar;
            const uint8_t *app = entering ? next : old;
            sheet_row(dst, app+src_y*row, entering ? a : b, y-top, 25*SCALE, (HEIGHT-top)*88/HEIGHT);
            break;
        }
        case UNLOCK:
            if (m->wallpaper) {
                unlock_row(dst, m->wallpaper, t < (y < HEIGHT/2 ? .47 : .31) ? old : next, y, t);
                break;
            }
            // A touch during initial prerender still has a defined transition.
            memcpy(dst, y < slide ? a : b, row);
            break;
        case FADE: {
            int distance = y-slide;
            if (distance < -48) memcpy(dst, a, row);
            else if (distance > 48) memcpy(dst, b, row);
            else blend(dst, a, b, (distance+48)*256/96);
            break;
        }
        default: memcpy(dst, b, row);
        }
    }
}
