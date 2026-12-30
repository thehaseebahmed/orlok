#pragma once

// Orlok's mark, the app icon's hand on its key: assets/switchblade-mark.svg is the small-size
// drawing, in the same 1024 units.
// Draw with the caller's current fill so the same path serves the template and both icon atlases.
// The names stay Switchblade's to keep upstream merges small (docs/UPSTREAM-SYNC.md).
#define SB_MARK_SPAN 1068.0 // the box around it; the drawing takes 92% of it
#define SB_MARK_CX 500.0
#define SB_MARK_CY 484.0
#define SB_MARK_FINE_PX 28.0 // from here up the hand has all its fingers; below, one fewer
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
        SB_MOVE(70, -8); SB_LINE(64, -4); SB_LINE(63, 2); SB_LINE(80, 28); SB_LINE(105, 55);
        SB_LINE(132, 95); SB_LINE(173, 139); SB_LINE(205, 188); SB_LINE(218, 235); SB_LINE(260, 320);
        SB_LINE(258, 329); SB_LINE(214, 412); SB_LINE(206, 422); SB_LINE(189, 454); SB_LINE(156, 491);
        SB_LINE(148, 540); SB_LINE(149, 576); SB_LINE(142, 612); SB_LINE(145, 639); SB_LINE(164, 699);
        SB_LINE(185, 729); SB_LINE(210, 754); SB_LINE(223, 776); SB_LINE(244, 780); SB_LINE(251, 773);
        SB_LINE(252, 757); SB_LINE(219, 680); SB_LINE(227, 588); SB_LINE(241, 555); SB_LINE(249, 520);
        SB_LINE(260, 503); SB_LINE(280, 489); SB_LINE(315, 454); SB_LINE(343, 418); SB_LINE(357, 420);
        SB_LINE(392, 463); SB_LINE(411, 494); SB_LINE(439, 518); SB_LINE(445, 527); SB_LINE(495, 647);
        SB_LINE(521, 727); SB_LINE(538, 760); SB_LINE(549, 806); SB_LINE(557, 823); SB_LINE(582, 826);
        SB_LINE(591, 808); SB_LINE(591, 719); SB_LINE(583, 684); SB_LINE(575, 612); SB_LINE(560, 553);
        SB_LINE(507, 459); SB_LINE(505, 447); SB_LINE(616, 503); SB_LINE(639, 527); SB_LINE(663, 570);
        SB_LINE(716, 635); SB_LINE(724, 655); SB_LINE(735, 741); SB_LINE(748, 754); SB_LINE(764, 745);
        SB_LINE(767, 740); SB_LINE(768, 715); SB_LINE(782, 669); SB_LINE(780, 618); SB_LINE(776, 604);
        SB_LINE(736, 516); SB_LINE(728, 480); SB_LINE(721, 467); SB_LINE(710, 457); SB_LINE(665, 436);
        SB_LINE(604, 383); SB_LINE(702, 393); SB_LINE(729, 411); SB_LINE(757, 437); SB_LINE(810, 465);
        SB_LINE(828, 479); SB_LINE(843, 497); SB_LINE(856, 528); SB_LINE(859, 552); SB_LINE(868, 578);
        SB_LINE(886, 586); SB_LINE(894, 582); SB_LINE(898, 569); SB_LINE(900, 521); SB_LINE(895, 482);
        SB_LINE(848, 412); SB_LINE(836, 388); SB_LINE(785, 334); SB_LINE(620, 287); SB_LINE(659, 278);
        SB_LINE(690, 263); SB_LINE(770, 274); SB_LINE(803, 288); SB_LINE(827, 292); SB_LINE(835, 298);
        SB_LINE(852, 313); SB_LINE(888, 363); SB_LINE(906, 372); SB_LINE(921, 360); SB_LINE(923, 354);
        SB_LINE(890, 271); SB_LINE(829, 225); SB_LINE(806, 216); SB_LINE(764, 191); SB_LINE(729, 178);
        SB_LINE(584, 200); SB_LINE(549, 208); SB_LINE(490, 215); SB_LINE(468, 226); SB_LINE(462, 224);
        SB_LINE(431, 212); SB_LINE(387, 173); SB_LINE(350, 128); SB_LINE(325, 102); SB_LINE(316, 81);
        SB_LINE(290, -7); SB_CLOSE();
        SB_MOVE(390, 817); SB_LINE(366, 936); SB_LINE(366, 948); SB_LINE(379, 964); SB_LINE(390, 967);
        SB_LINE(450, 970); SB_LINE(511, 967); SB_LINE(765, 969); SB_LINE(776, 966); SB_LINE(784, 957);
        SB_LINE(787, 945); SB_LINE(779, 885); SB_LINE(754, 788); SB_LINE(738, 787); SB_LINE(724, 780);
        SB_LINE(708, 761); SB_LINE(702, 750); SB_LINE(625, 752); SB_LINE(623, 772); SB_LINE(625, 809);
        SB_LINE(618, 833); SB_LINE(605, 851); SB_LINE(587, 860); SB_LINE(550, 857); SB_LINE(530, 844);
        SB_LINE(522, 831); SB_LINE(508, 779); SB_LINE(495, 750); SB_LINE(478, 749); SB_LINE(419, 755);
        SB_LINE(410, 761); SB_LINE(405, 771); SB_CLOSE();
    } else {
        SB_MOVE(269, 339); SB_LINE(163, 506); SB_LINE(151, 656); SB_LINE(157, 674); SB_LINE(235, 774);
        SB_LINE(243, 778); SB_LINE(257, 772); SB_LINE(258, 762); SB_LINE(214, 652); SB_LINE(240, 540);
        SB_LINE(352, 413); SB_LINE(368, 414); SB_LINE(375, 430); SB_LINE(483, 588); SB_LINE(539, 782);
        SB_LINE(544, 786); SB_LINE(579, 786); SB_LINE(584, 781); SB_LINE(560, 562); SB_LINE(557, 552);
        SB_LINE(483, 405); SB_LINE(495, 404); SB_LINE(690, 510); SB_LINE(740, 619); SB_LINE(759, 744);
        SB_LINE(769, 753); SB_LINE(777, 752); SB_LINE(785, 742); SB_LINE(801, 614); SB_LINE(760, 463);
        SB_LINE(754, 455); SB_LINE(583, 336); SB_LINE(584, 316); SB_LINE(746, 298); SB_LINE(852, 353);
        SB_LINE(916, 454); SB_LINE(922, 459); SB_LINE(930, 459); SB_LINE(939, 448); SB_LINE(897, 314);
        SB_LINE(768, 223); SB_LINE(752, 219); SB_LINE(498, 225); SB_LINE(482, 228); SB_LINE(425, 215);
        SB_LINE(326, 103); SB_LINE(289, -5); SB_LINE(86, -5); SB_LINE(84, 3); SB_LINE(198, 174);
        SB_CLOSE();
        SB_MOVE(330, 980); SB_LINE(810, 980); SB_LINE(760, 800); SB_LINE(619, 800); SB_LINE(602, 819);
        SB_LINE(578, 826); SB_LINE(530, 823); SB_LINE(514, 814); SB_LINE(504, 800); SB_LINE(380, 800);
        SB_CLOSE();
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
