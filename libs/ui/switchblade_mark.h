#pragma once

// Orlok's mark, a coffin of three tiled windows: assets/switchblade-mark.svg is the large-size
// drawing, in the same 1000 units. The caller's square is 1000 units wide, clear edge included, so in
// the 20 pt menu bar image a Retina pixel is 25 units and a plain one 50, and every gap fills whole pixels.
// Draw with the caller's current fill so the same path serves the template and both icon atlases.
// The names stay Switchblade's to keep upstream merges small (docs/UPSTREAM-SYNC.md).
#define SB_MARK_SPAN 1000.0
#define SB_MARK_CX 500.0
#define SB_MARK_CY 500.0
#define SB_MARK_FINE_PX 28.0 // from here up the gap is centered and corners are round; below, it is one pixel and sharp
#include <math.h>
#include <stdbool.h>
#ifdef __APPLE__
static inline void switchblade_mark(CGContextRef ctx, CGFloat w, CGFloat h) {
    const CGFloat s = (w < h ? w : h) / SB_MARK_SPAN;
    const CGSize px = CGContextConvertSizeToDeviceSpace(ctx, CGSizeMake(w < h ? w : h, 0));
    const bool fine = hypot(px.width, px.height) >= SB_MARK_FINE_PX;
    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx, w / 2, h / 2);
    CGContextScaleCTM(ctx, s, -s);
    CGContextTranslateCTM(ctx, -SB_MARK_CX, -SB_MARK_CY);
    CGContextBeginPath(ctx);
#define SB_MOVE(...) CGContextMoveToPoint(ctx, __VA_ARGS__)
#define SB_LINE(...) CGContextAddLineToPoint(ctx, __VA_ARGS__)
#define SB_CLOSE() CGContextClosePath(ctx)
#elif defined(_WIN32)
#include <stdint.h>

typedef struct {
    double pts[256 * 2];
    uint32_t sub_off[4];
    uint32_t sub_len[4];
    uint32_t nsub;
    uint32_t npts;
    double tx, ty, sc;
} SbWinMarkPath;

static inline void sb_win_mark_push(SbWinMarkPath *p, double x, double y) {
    if (p->nsub == 0u || p->npts >= 256u) return;
    p->pts[p->npts * 2u] = p->tx + x * p->sc;
    p->pts[p->npts * 2u + 1u] = p->ty + y * p->sc;
    p->npts++;
    p->sub_len[p->nsub - 1u]++;
}

static inline void sb_win_mark_move(SbWinMarkPath *p, double x, double y) {
    if (p->nsub >= 4u) return;
    p->sub_off[p->nsub] = p->npts;
    p->sub_len[p->nsub] = 0u;
    p->nsub++;
    sb_win_mark_push(p, x, y);
}

static inline void switchblade_mark(uint8_t *dst_rgba, uint32_t w, uint32_t h) {
    if (!dst_rgba || w == 0u || h == 0u) return;
    const double s = (double)(w < h ? w : h) / SB_MARK_SPAN;
    const bool fine = (double)(w < h ? w : h) >= SB_MARK_FINE_PX;
    SbWinMarkPath mp;
    mp.nsub = 0u;
    mp.npts = 0u;
    mp.tx = (double)w * 0.5 - SB_MARK_CX * s;
    mp.ty = (double)h * 0.5 - SB_MARK_CY * s;
    mp.sc = s;
#define SB_MOVE(x, y) sb_win_mark_move(&mp, (x), (y))
#define SB_LINE(x, y) sb_win_mark_push(&mp, (x), (y))
#define SB_CLOSE() ((void)0)
#else
// The caller has set up a 24 x 24 grid.
static inline void switchblade_mark(cairo_t *ctx) {
    double px_x = 24.0, px_y = 0.0;
    cairo_user_to_device_distance(ctx, &px_x, &px_y);
    const bool fine = hypot(px_x, px_y) >= SB_MARK_FINE_PX;
    cairo_save(ctx);
    cairo_translate(ctx, 12.0, 12.0);
    cairo_scale(ctx, 24.0 / SB_MARK_SPAN, 24.0 / SB_MARK_SPAN);
    cairo_translate(ctx, -SB_MARK_CX, -SB_MARK_CY);
    cairo_set_fill_rule(ctx, CAIRO_FILL_RULE_EVEN_ODD);
#define SB_MOVE(...) cairo_move_to(ctx, __VA_ARGS__)
#define SB_LINE(...) cairo_line_to(ctx, __VA_ARGS__)
#define SB_CLOSE() cairo_close_path(ctx)
#endif
    if (fine) {
        SB_MOVE(340, 54); SB_LINE(333, 58); SB_LINE(317, 71); SB_LINE(141, 304); SB_LINE(132, 322);
        SB_LINE(131, 330); SB_LINE(132, 347); SB_LINE(288, 911); SB_LINE(290, 916); SB_LINE(303, 935);
        SB_LINE(312, 942); SB_LINE(334, 949); SB_LINE(340, 950); SB_LINE(458, 950); SB_LINE(466, 948);
        SB_LINE(473, 941); SB_LINE(475, 932); SB_LINE(475, 68); SB_LINE(473, 59); SB_LINE(466, 52);
        SB_LINE(458, 50); SB_LINE(360, 50); SB_CLOSE();
        SB_MOVE(868, 351); SB_LINE(869, 330); SB_LINE(868, 322); SB_LINE(859, 304); SB_LINE(680, 68);
        SB_LINE(667, 58); SB_LINE(660, 54); SB_LINE(640, 50); SB_LINE(542, 50); SB_LINE(534, 52);
        SB_LINE(527, 59); SB_LINE(525, 68); SB_LINE(525, 432); SB_LINE(527, 441); SB_LINE(534, 448);
        SB_LINE(542, 450); SB_LINE(827, 450); SB_LINE(837, 446); SB_LINE(844, 437); SB_CLOSE();
        SB_MOVE(660, 950); SB_LINE(666, 949); SB_LINE(688, 942); SB_LINE(697, 935); SB_LINE(710, 916);
        SB_LINE(712, 911); SB_LINE(820, 522); SB_LINE(820, 514); SB_LINE(817, 507); SB_LINE(811, 502);
        SB_LINE(803, 500); SB_LINE(542, 500); SB_LINE(534, 502); SB_LINE(527, 509); SB_LINE(525, 518);
        SB_LINE(525, 932); SB_LINE(527, 941); SB_LINE(534, 948); SB_LINE(542, 950); SB_CLOSE();
    } else {
        SB_MOVE(334, 50); SB_LINE(125, 300); SB_LINE(299, 950); SB_LINE(500, 950); SB_LINE(500, 50);
        SB_CLOSE();
        SB_MOVE(875, 300); SB_LINE(666, 50); SB_LINE(550, 50); SB_LINE(550, 450); SB_LINE(835, 450);
        SB_CLOSE();
        SB_MOVE(701, 950); SB_LINE(821, 500); SB_LINE(550, 500); SB_LINE(550, 950); SB_CLOSE();
    }
#undef SB_MOVE
#undef SB_LINE
#undef SB_CLOSE
#undef SB_MARK_SPAN
#undef SB_MARK_CX
#undef SB_MARK_CY
#undef SB_MARK_FINE_PX
#ifdef __APPLE__
    CGContextEOFillPath(ctx);
    CGContextRestoreGState(ctx);
#elif defined(_WIN32)
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            uint32_t hits = 0u;
            for (uint32_t sy = 0u; sy < 4u; sy++) {
                double py = (double)y + ((double)sy + 0.5) * 0.25;
                for (uint32_t sx = 0u; sx < 4u; sx++) {
                    double px = (double)x + ((double)sx + 0.5) * 0.25;
                    bool inside = false;
                    for (uint32_t si = 0u; si < mp.nsub; si++) {
                        const double *pt = mp.pts + (size_t)mp.sub_off[si] * 2u;
                        uint32_t n = mp.sub_len[si];
                        for (uint32_t i = 0u, j = n ? n - 1u : 0u; i < n; j = i++) {
                            double xi = pt[i * 2u], yi = pt[i * 2u + 1u];
                            double xj = pt[j * 2u], yj = pt[j * 2u + 1u];
                            if (((yi > py) != (yj > py)) &&
                                (px < (xj - xi) * (py - yi) / (yj - yi) + xi)) {
                                inside = !inside;
                            }
                        }
                    }
                    if (inside) hits++;
                }
            }
            if (hits > 0u) {
                double a = (double)hits / 16.0;
                uint8_t *d = dst_rgba + ((size_t)y * w + x) * 4u;
                double da = (double)d[3] / 255.0;
                double oa = a + da * (1.0 - a);
                if (oa > 0.0) {
                    double r = (255.0 * a + (double)d[0] * da * (1.0 - a)) / oa;
                    double g = (255.0 * a + (double)d[1] * da * (1.0 - a)) / oa;
                    double b = (255.0 * a + (double)d[2] * da * (1.0 - a)) / oa;
                    d[0] = (uint8_t)(r > 255.0 ? 255.0 : floor(r + 0.5));
                    d[1] = (uint8_t)(g > 255.0 ? 255.0 : floor(g + 0.5));
                    d[2] = (uint8_t)(b > 255.0 ? 255.0 : floor(b + 0.5));
                    d[3] = (uint8_t)(oa >= 1.0 ? 255.0 : floor(oa * 255.0 + 0.5));
                }
            }
        }
    }
#else
    cairo_fill(ctx);
    cairo_restore(ctx);
#endif
}
