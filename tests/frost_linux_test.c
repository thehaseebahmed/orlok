// Headless wgpu regression tests for Linux QUAD_FROST scroll-edge and popover compositing.
// Run on Linux (requires libgui2linux.a, libwgpu_native.a, and a Vulkan ICD such as lavapipe):
//   clang -std=c11 -O2 -Wall -Wextra -Werror \
//     -Ilibs/gui2/linux -Ilibs/ui/mac -Ilibs/switchblade_host/mac \
//     tests/frost_linux_test.c libs/ui/.build/linux/libgui2linux.a libs/ui/.build/linux/libwgpu_native.a \
//     $(pkg-config --libs freetype2 harfbuzz fontconfig libpng cairo wayland-client xkbcommon xcb) \
//     -lpthread -ldl -lm -o .build/frost_linux_test && .build/frost_linux_test
#define _GNU_SOURCE
#include "gui2_linux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PANEL_W 750u
#define PANEL_H 460u
#define SCALE   2u
#define PX_W    (PANEL_W * SCALE)
#define PX_H    (PANEL_H * SCALE)

#define FLAG_SQUIRCLE      1u
#define FLAG_PANEL_CORNER  2u
#define FLAG_OVERLAY       4u
#define FLAG_FROST_DOWN    (FLAG_OVERLAY | 256u | GUI2_QUAD_FROST)
#define FLAG_FROST_UP      (FLAG_OVERLAY | 512u | GUI2_QUAD_FROST)
#define FLAG_FROST_PANEL   (FLAG_OVERLAY | FLAG_SQUIRCLE | GUI2_QUAD_FROST)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s:%d %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static int iabs(int v) { return v < 0 ? -v : v; }

static const uint8_t *px_at(const uint8_t *bgra, uint32_t x_pt, uint32_t y_pt) {
    uint32_t x = x_pt * SCALE;
    uint32_t y = y_pt * SCALE;
    return bgra + ((size_t)y * PX_W + x) * 4u;
}

static void check_near(const char *label, const uint8_t *got, const uint8_t *ref, int tol) {
    if (iabs((int)got[0] - (int)ref[0]) > tol ||
        iabs((int)got[1] - (int)ref[1]) > tol ||
        iabs((int)got[2] - (int)ref[2]) > tol ||
        iabs((int)got[3] - (int)ref[3]) > tol) {
        fprintf(stderr,
                "FAIL: %s BGRA=(%u,%u,%u,%u) expected near (%u,%u,%u,%u) tol=%d\n",
                label, got[0], got[1], got[2], got[3],
                ref[0], ref[1], ref[2], ref[3], tol);
        exit(1);
    }
}

static QuadInst make_light_panel(void) {
    QuadInst q;
    memset(&q, 0, sizeof(q));
    q.rect = (blood_f32x4){ 0.0f, 0.0f, (float)PANEL_W, (float)PANEL_H };
    q.kind = 0u;
    q.flags = FLAG_PANEL_CORNER;
    q.radii = (blood_f16x4){ (_Float16)22.0f, (_Float16)22.0f, (_Float16)22.0f, (_Float16)22.0f };
    // Premultiplied translucent Light panel (straight linear ~0.90, alpha 0.80) with a dark 1 pt rim.
    q.border = (blood_f16x4){ (_Float16)1.0f, (_Float16)0.0f, (_Float16)0.0f, (_Float16)0.0f };
    q.fill = (blood_f16x4){ (_Float16)0.72f, (_Float16)0.72f, (_Float16)0.72f, (_Float16)0.80f };
    q.second_ink = (blood_f16x4){ (_Float16)0.02f, (_Float16)0.02f, (_Float16)0.02f, (_Float16)0.25f };
    return q;
}

static QuadInst make_rect(float x, float y, float w, float h, float r, float g, float b, float a) {
    QuadInst q;
    memset(&q, 0, sizeof(q));
    q.rect = (blood_f32x4){ x, y, w, h };
    q.kind = 0u;
    q.flags = FLAG_SQUIRCLE;
    q.fill = (blood_f16x4){ (_Float16)r, (_Float16)g, (_Float16)b, (_Float16)a };
    return q;
}

static QuadInst make_frost(float x, float y, float w, float h, float radius, uint32_t flags, float alpha) {
    QuadInst q;
    memset(&q, 0, sizeof(q));
    q.rect = (blood_f32x4){ x, y, w, h };
    q.kind = 0u;
    q.flags = flags;
    q.radii = (blood_f16x4){ (_Float16)radius, (_Float16)radius, (_Float16)radius, (_Float16)radius };
    q.border = (blood_f16x4){ (_Float16)0.0f, (_Float16)0.0f, (_Float16)0.0f, (_Float16)alpha };
    return q;
}

static void render_and_read(Gui2LinuxGpu *g, const QuadInst *quads, uint32_t n, uint8_t *bgra) {
    size_t cap = (size_t)PX_W * PX_H * 4u;
    // preview_backdrop = false clears to transparent black (0,0,0,0), matching live Wayland/X11.
    CHECK(gui2_linux_gpu_render(g, quads, n, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, false) > 0u);
    CHECK(gui2_linux_gpu_read_pixels(g, bgra, cap) == cap);
}

static void test_light_header_scroll_frost(Gui2LinuxGpu *g, uint8_t *bgra) {
    QuadInst quads[4];
    quads[0] = make_light_panel();
    // Scrolled dark row + bright red icon peeking under the 56 pt search header.
    quads[1] = make_rect(12.0f, 34.0f, 726.0f, 44.0f, 0.04f, 0.04f, 0.04f, 1.0f);
    quads[2] = make_rect(20.0f, 38.0f, 24.0f, 24.0f, 0.85f, 0.05f, 0.05f, 1.0f);
    // Exact Root header scroll-edge frost band from view_emit_edge_blur (x=2, y=2, w=746, h=68).
    quads[3] = make_frost(2.0f, 2.0f, 746.0f, 68.0f, 0.0f, FLAG_FROST_UP, 1.0f);

    render_and_read(g, quads, 4u, bgra);

    const uint8_t *corner = px_at(bgra, 2u, 2u);
    const uint8_t *ref = px_at(bgra, 375u, 200u);
    const uint8_t *hdr_c = px_at(bgra, 375u, 24u);
    const uint8_t *hdr_top = px_at(bgra, 375u, 12u);
    const uint8_t *hdr_l = px_at(bgra, 28u, 24u);
    const uint8_t *hdr_r = px_at(bgra, 722u, 24u);
    const uint8_t *hdr_veil = px_at(bgra, 375u, 38u);
    const uint8_t *row_below = px_at(bgra, 375u, 74u);

    printf("header: ref=(%u,%u,%u,%u) c=(%u,%u,%u,%u) top=(%u,%u,%u,%u) l=(%u,%u,%u,%u) r=(%u,%u,%u,%u) veil=(%u,%u,%u,%u)\n",
           ref[2], ref[1], ref[0], ref[3],
           hdr_c[2], hdr_c[1], hdr_c[0], hdr_c[3],
           hdr_top[2], hdr_top[1], hdr_top[0], hdr_top[3],
           hdr_l[2], hdr_l[1], hdr_l[0], hdr_l[3],
           hdr_r[2], hdr_r[1], hdr_r[0], hdr_r[3],
           hdr_veil[2], hdr_veil[1], hdr_veil[0], hdr_veil[3]);

    CHECK(corner[3] == 0u);
    check_near("header_center", hdr_c, ref, 2);
    check_near("header_top", hdr_top, ref, 2);
    check_near("header_left", hdr_l, ref, 2);
    check_near("header_right", hdr_r, ref, 2);
    // At y=38 (t = 1 - 36/68 = 0.47 >= 0.39), the scrolled row must be fully veiled into the panel glass.
    check_near("header_veiled_row", hdr_veil, ref, 2);
    // Below the 70 pt band, the dark row stays un-veiled.
    CHECK(row_below[0] < 80u && row_below[1] < 80u && row_below[2] < 80u && row_below[3] >= 250u);
}

static void test_footer_and_overlapping_popover_frost(Gui2LinuxGpu *g, uint8_t *bgra) {
    QuadInst quads[3];
    quads[0] = make_light_panel();
    quads[1] = make_frost(2.0f, 402.0f, 746.0f, 34.0f, 0.0f, FLAG_FROST_DOWN, 1.0f);
    quads[2] = make_frost(500.0f, 300.0f, 220.0f, 120.0f, 12.0f, FLAG_FROST_PANEL, 1.0f);

    render_and_read(g, quads, 3u, bgra);

    const uint8_t *ref = px_at(bgra, 375u, 200u);
    const uint8_t *foot = px_at(bgra, 200u, 425u);
    const uint8_t *pop = px_at(bgra, 610u, 360u);
    const uint8_t *overlap = px_at(bgra, 610u, 412u);

    check_near("footer_center", foot, ref, 2);
    check_near("popover_center", pop, ref, 3);
    check_near("popover_footer_overlap", overlap, ref, 3);
}

static void test_inset_header_scroll_frost(Gui2LinuxGpu *g, uint8_t *bgra) {
    QuadInst quads[3];
    quads[0] = make_light_panel();
    quads[1] = make_rect(12.0f, 80.0f, 306.0f, 36.0f, 0.04f, 0.04f, 0.04f, 1.0f);
    // Short (!chrome, h=22 <= 28) inset scroll-edge band under filter chips.
    quads[2] = make_frost(2.0f, 80.0f, 326.0f, 22.0f, 0.0f, FLAG_FROST_UP, 1.0f);

    render_and_read(g, quads, 3u, bgra);

    const uint8_t *ref = px_at(bgra, 375u, 200u);
    const uint8_t *top_edge = px_at(bgra, 160u, 81u);
    check_near("inset_header_top", top_edge, ref, 3);
}

int main(void) {
    Gui2LinuxSurfaceDesc hd = { .kind = GUI2_LINUX_SURFACE_HEADLESS };
    Gui2LinuxGpu *g = gui2_linux_gpu_create(&hd, PANEL_W, PANEL_H, (float)SCALE, true);
    CHECK(g != NULL);
    uint8_t *bgra = (uint8_t *)calloc((size_t)PX_W * PX_H * 4u, 1u);
    CHECK(bgra != NULL);

    test_light_header_scroll_frost(g, bgra);
    test_footer_and_overlapping_popover_frost(g, bgra);
    // Verify lazy scroll/frost targets release cleanly while hidden and recreate on the next frame.
    gui2_linux_gpu_release_hidden(g);
    test_inset_header_scroll_frost(g, bgra);
    test_light_header_scroll_frost(g, bgra);

    free(bgra);
    gui2_linux_gpu_destroy(g);
    printf("frost_linux_test: ok\n");
    return 0;
}