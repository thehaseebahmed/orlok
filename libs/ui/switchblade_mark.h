#pragma once

// Orlok's mark, the shadow hand over a key: assets/switchblade-mark.svg is the small-size
// drawing, in the same 1024 units.
// Draw with the caller's current fill so the same path serves the template and both icon atlases.
// The names stay Switchblade's to keep upstream merges small (docs/UPSTREAM-SYNC.md).
#define SB_MARK_SPAN (1024.0 / 0.9) // the drawing takes 90% of the box
#define SB_MARK_CX 497.0
#define SB_MARK_CY 480.0
#define SB_MARK_FINE_PX 28.0 // from here up the hand has all its fingers; below, one fewer and thicker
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
        SB_MOVE(203, 171); SB_LINE(275, 337); SB_LINE(276, 340); SB_LINE(275, 343); SB_LINE(173, 501);
        SB_LINE(169, 508); SB_LINE(167, 517); SB_LINE(157, 656); SB_LINE(159, 664); SB_LINE(162, 670);
        SB_LINE(240, 770); SB_LINE(244, 772); SB_LINE(248, 771); SB_LINE(252, 768); SB_LINE(252, 763);
        SB_LINE(208, 652); SB_LINE(234, 537); SB_LINE(348, 409); SB_LINE(350, 407); SB_LINE(353, 407);
        SB_LINE(369, 408); SB_LINE(373, 410); SB_LINE(377, 420); SB_LINE(380, 427); SB_LINE(488, 585);
        SB_LINE(545, 780); SB_LINE(578, 780); SB_LINE(554, 563); SB_LINE(552, 555); SB_LINE(477, 406);
        SB_LINE(477, 402); SB_LINE(480, 399); SB_LINE(493, 397); SB_LINE(497, 398); SB_LINE(695, 506);
        SB_LINE(746, 617); SB_LINE(765, 742); SB_LINE(767, 745); SB_LINE(770, 747); SB_LINE(774, 747);
        SB_LINE(777, 745); SB_LINE(779, 741); SB_LINE(795, 613); SB_LINE(795, 608); SB_LINE(754, 465);
        SB_LINE(749, 458); SB_LINE(743, 452); SB_LINE(578, 340); SB_LINE(577, 338); SB_LINE(576, 335);
        SB_LINE(578, 325); SB_LINE(578, 314); SB_LINE(580, 311); SB_LINE(583, 310); SB_LINE(744, 292);
        SB_LINE(747, 292); SB_LINE(856, 348); SB_LINE(920, 450); SB_LINE(924, 453); SB_LINE(928, 453);
        SB_LINE(930, 452); SB_LINE(932, 449); SB_LINE(933, 447); SB_LINE(933, 444); SB_LINE(894, 322);
        SB_LINE(892, 318); SB_LINE(888, 314); SB_LINE(770, 231); SB_LINE(765, 228); SB_LINE(759, 226);
        SB_LINE(752, 225); SB_LINE(498, 231); SB_LINE(491, 232); SB_LINE(482, 234); SB_LINE(423, 221);
        SB_LINE(421, 220); SB_LINE(321, 106); SB_LINE(286, 0); SB_LINE(89, 0); SB_CLOSE();
        SB_MOVE(403, 850); SB_LINE(395, 852); SB_LINE(390, 856); SB_LINE(386, 862); SB_LINE(384, 869);
        SB_LINE(384, 943); SB_LINE(386, 949); SB_LINE(389, 953); SB_LINE(394, 957); SB_LINE(399, 959);
        SB_LINE(404, 960); SB_LINE(749, 960); SB_LINE(755, 959); SB_LINE(761, 955); SB_LINE(765, 950);
        SB_LINE(767, 945); SB_LINE(768, 940); SB_LINE(768, 867); SB_LINE(766, 861); SB_LINE(763, 857);
        SB_LINE(758, 853); SB_LINE(753, 851); SB_LINE(748, 850); SB_CLOSE();
    } else {
        SB_MOVE(188, 147); SB_LINE(274, 287); SB_LINE(144, 445); SB_LINE(139, 454); SB_LINE(136, 464);
        SB_LINE(124, 608); SB_LINE(125, 619); SB_LINE(129, 629); SB_LINE(204, 749); SB_LINE(210, 755);
        SB_LINE(215, 758); SB_LINE(222, 760); SB_LINE(229, 760); SB_LINE(234, 758); SB_LINE(239, 755);
        SB_LINE(244, 749); SB_LINE(247, 744); SB_LINE(248, 737); SB_LINE(248, 732); SB_LINE(246, 727);
        SB_LINE(197, 606); SB_LINE(217, 490); SB_LINE(356, 344); SB_LINE(473, 537); SB_LINE(539, 768);
        SB_LINE(602, 768); SB_LINE(552, 508); SB_LINE(549, 500); SB_LINE(463, 333); SB_LINE(480, 331);
        SB_LINE(490, 329); SB_LINE(503, 324); SB_LINE(513, 317); SB_LINE(727, 340); SB_LINE(827, 455);
        SB_LINE(849, 647); SB_LINE(852, 653); SB_LINE(856, 658); SB_LINE(862, 662); SB_LINE(867, 664);
        SB_LINE(874, 664); SB_LINE(881, 662); SB_LINE(887, 659); SB_LINE(891, 654); SB_LINE(895, 647);
        SB_LINE(896, 640); SB_LINE(898, 440); SB_LINE(896, 430); SB_LINE(895, 425); SB_LINE(891, 419);
        SB_LINE(782, 275); SB_LINE(773, 266); SB_LINE(764, 261); SB_LINE(756, 259); SB_LINE(523, 217);
        SB_LINE(512, 206); SB_LINE(503, 200); SB_LINE(497, 197); SB_LINE(410, 169); SB_LINE(314, 72);
        SB_LINE(292, 0); SB_LINE(96, 0); SB_CLOSE();
        SB_MOVE(384, 960); SB_LINE(832, 960); SB_LINE(832, 832); SB_LINE(384, 832); SB_CLOSE();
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
