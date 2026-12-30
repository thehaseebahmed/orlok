// Linux image/thumbnail decoder, LRU cache, and optional headless wgpu ImageInst render tests.
// CPU-only:
//   clang -std=c11 -O2 -Wall -Wextra -Werror -Ilibs/gui2/linux -Ilibs/ui/mac -Ilibs/switchblade_host/mac \
//     $(pkg-config --cflags cairo) tests/image_linux_test.c libs/gui2/linux/image_linux.c \
//     $(pkg-config --libs cairo) -lpthread -ldl -lm -o .build/image_linux_test && .build/image_linux_test
// With headless wgpu (requires libgui2linux.a, libwgpu_native.a, and a Vulkan ICD such as lavapipe):
//   clang -std=c11 -O2 -Wall -Wextra -Werror -DSB_TEST_WGPU \
//     -Ilibs/gui2/linux -Ilibs/ui/mac -Ilibs/switchblade_host/mac $(pkg-config --cflags cairo) \
//     tests/image_linux_test.c libs/ui/.build/linux/libgui2linux.a libs/ui/.build/linux/libwgpu_native.a \
//     $(pkg-config --libs freetype2 harfbuzz fontconfig libpng cairo wayland-client xkbcommon xcb) \
//     -lpthread -ldl -lm -o .build/image_linux_wgpu_test && .build/image_linux_wgpu_test
#define _GNU_SOURCE
#include "image_linux.h"
#include "orlok_icon.h"
#include "switchblade_abi.h"

#ifdef SB_TEST_WGPU
#include "gui2_linux.h"
#endif

#include <cairo/cairo.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s:%d %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void write_solid_png(const char *path, int w, int h, double r, double g, double b, double a) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    CHECK(s && cairo_surface_status(s) == CAIRO_STATUS_SUCCESS);
    cairo_t *cr = cairo_create(s);
    CHECK(cr && cairo_status(cr) == CAIRO_STATUS_SUCCESS);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, r, g, b, a);
    cairo_paint(cr);
    cairo_destroy(cr);
    CHECK(cairo_surface_write_to_png(s, path) == CAIRO_STATUS_SUCCESS);
    cairo_surface_destroy(s);
}

static void write_bytes(const char *path, const uint8_t *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    CHECK(fwrite(data, 1, len, fp) == len);
    CHECK(fclose(fp) == 0);
}

static void write_fake_png_ihdr(const char *path, uint32_t w, uint32_t h) {
    uint8_t buf[40];
    memset(buf, 0, sizeof(buf));
    static const uint8_t sig[8] = { 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };
    memcpy(buf, sig, 8);
    buf[11] = 13u;
    memcpy(buf + 12, "IHDR", 4);
    buf[16] = (uint8_t)(w >> 24); buf[17] = (uint8_t)(w >> 16);
    buf[18] = (uint8_t)(w >> 8);  buf[19] = (uint8_t)w;
    buf[20] = (uint8_t)(h >> 24); buf[21] = (uint8_t)(h >> 16);
    buf[22] = (uint8_t)(h >> 8);  buf[23] = (uint8_t)h;
    buf[24] = 8u; buf[25] = 6u;
    write_bytes(path, buf, sizeof(buf));
}

typedef struct {
    uint32_t     uploads;
    uint32_t     releases;
    uint32_t     destroy_now_releases;
    uint32_t     last_released_slot;
    bool         live[SB_THUMB_SLOT_CAP + 1u];
    _Atomic int  wakes;
} MockGpu;

static uint32_t mock_upload(void *ctx, uint32_t slot, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h) {
    MockGpu *m = (MockGpu *)ctx;
    CHECK(slot >= 1u && slot <= SB_THUMB_SLOT_CAP);
    CHECK(rgba != NULL && len == (uint64_t)w * (uint64_t)h * 4u);
    m->uploads++;
    m->live[slot] = true;
    return slot;
}

static void mock_release(void *ctx, uint32_t slot, bool destroy_now) {
    MockGpu *m = (MockGpu *)ctx;
    CHECK(slot >= 1u && slot <= SB_THUMB_SLOT_CAP);
    m->releases++;
    if (destroy_now) m->destroy_now_releases++;
    m->last_released_slot = slot;
    m->live[slot] = false;
}

static void mock_wake(void *ctx) {
    MockGpu *m = (MockGpu *)ctx;
    atomic_fetch_add(&m->wakes, 1);
}

static void test_decode_and_guards(const char *dir) {
    char p_red[512], p_semi[512], p_big[512], p_link[512], p_fifo[512];
    char p_wide[512], p_mp[512], p_svg[512], p_gif[512], p_gif_big[512];
    snprintf(p_red, sizeof(p_red), "%s/red.png", dir);
    snprintf(p_semi, sizeof(p_semi), "%s/semi.png", dir);
    snprintf(p_big, sizeof(p_big), "%s/big.png", dir);
    snprintf(p_link, sizeof(p_link), "%s/link.png", dir);
    snprintf(p_fifo, sizeof(p_fifo), "%s/pipe.png", dir);
    snprintf(p_wide, sizeof(p_wide), "%s/wide.png", dir);
    snprintf(p_mp, sizeof(p_mp), "%s/mp.png", dir);
    snprintf(p_svg, sizeof(p_svg), "%s/fake.svg", dir);
    snprintf(p_gif, sizeof(p_gif), "%s/tiny.gif", dir);
    snprintf(p_gif_big, sizeof(p_gif_big), "%s/huge.gif", dir);

    write_solid_png(p_red, 200, 100, 1.0, 0.0, 0.0, 1.0);
    write_solid_png(p_semi, 64, 64, 200.0 / 255.0, 100.0 / 255.0, 50.0 / 255.0, 128.0 / 255.0);
    write_solid_png(p_big, 2048, 1024, 0.0, 0.5, 1.0, 1.0);
    CHECK(symlink(p_red, p_link) == 0);
    CHECK(mkfifo(p_fifo, 0600) == 0);
    write_fake_png_ihdr(p_wide, 9000u, 16u);
    write_fake_png_ihdr(p_mp, 6000u, 6000u);
    static const uint8_t svg[] = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"/>";
    write_bytes(p_svg, svg, sizeof(svg) - 1u);

    // 1. THUMB_MINI: 64x64, rounded transparent corner, opaque red center.
    uint16_t ow = 0, oh = 0;
    uint8_t *px = sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_red, strlen(p_red), 64, 64, 0, 2.0f, &ow, &oh);
    CHECK(px && ow == 64 && oh == 64);
    CHECK(px[3] == 0u); // top-left corner clipped
    const uint8_t *mid = px + (32u * 64u + 32u) * 4u;
    CHECK(mid[0] == 255u && mid[1] == 0u && mid[2] == 0u && mid[3] == 255u);
    free(px);

    // 2. Straight-alpha unpremultiply on semi-transparent PNG.
    px = sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)p_semi, strlen(p_semi), 300, 200, 128, 1.0f, &ow, &oh);
    CHECK(px && ow == 64 && oh == 64);
    mid = px + (32u * 64u + 32u) * 4u;
    CHECK(abs((int)mid[0] - 200) <= 2 && abs((int)mid[1] - 100) <= 2 &&
          abs((int)mid[2] - 50) <= 2 && abs((int)mid[3] - 128) <= 2);
    free(px);

    // 3. THUMB_PREVIEW preserves aspect ratio and caps max edge at 1536 px.
    px = sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)p_red, strlen(p_red), 340, 192, 144, 2.0f, &ow, &oh);
    CHECK(px && ow == 200 && oh == 100 && px[3] == 0u);
    free(px);

    px = sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)p_big, strlen(p_big), 340, 192, 144, 2.0f, &ow, &oh);
    CHECK(px && ow == 1536 && oh == 768 && px[3] == 0u);
    free(px);

    // 4. THUMB_CARD with fractional scale and rounded corners.
    px = sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_CARD, (const uint8_t *)p_red, strlen(p_red), 120, 90, 128, 1.5f, &ow, &oh);
    CHECK(px && ow == 120 && oh == 90 && px[3] == 0u);
    mid = px + (45u * 120u + 60u) * 4u;
    CHECK(mid[0] == 255u && mid[1] == 0u && mid[2] == 0u && mid[3] == 255u);
    free(px);

    // 5. Safety guards: symlink, directory, FIFO, embedded NUL, oversized IHDR, SVG, bad kind.
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_link, strlen(p_link), 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)dir, strlen(dir), 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_fifo, strlen(p_fifo), 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_red, strlen(p_red) + 1u, 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)p_wide, strlen(p_wide), 300, 200, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)p_mp, strlen(p_mp), 300, 200, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_svg, strlen(p_svg), 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_FAVICON, (const uint8_t *)p_red, strlen(p_red), 64, 64, 0, 1.0f, &ow, &oh));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_CONTACT, (const uint8_t *)p_red, strlen(p_red), 64, 64, 0, 1.0f, &ow, &oh));

    // 6. Optional gdk-pixbuf GIF decode + oversized dimension rejection.
    // Minimal 1x1 solid green GIF89a (35 bytes).
    static const uint8_t gif1x1[] = {
        'G','I','F','8','9','a', 0x01,0x00, 0x01,0x00, 0x80, 0x00, 0x00,
        0x00,0xFF,0x00, 0x00,0x00,0x00,
        0x2C, 0x00,0x00, 0x00,0x00, 0x01,0x00, 0x01,0x00, 0x00,
        0x02, 0x02, 0x44, 0x01, 0x00, 0x3B
    };
    write_bytes(p_gif, gif1x1, sizeof(gif1x1));
    uint8_t gif_huge[sizeof(gif1x1)];
    memcpy(gif_huge, gif1x1, sizeof(gif1x1));
    gif_huge[6] = 0x10; gif_huge[7] = 0x27; // 10000
    gif_huge[8] = 0x10; gif_huge[9] = 0x27; // 10000
    write_bytes(p_gif_big, gif_huge, sizeof(gif_huge));
    CHECK(!sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_gif_big, strlen(p_gif_big), 64, 64, 0, 1.0f, &ow, &oh));

    void *pb_dl = dlopen("libgdk_pixbuf-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
    const char *pb_env = getenv("SWITCHBLADE_GDK_PIXBUF");
    if (pb_dl && (!pb_env || strcmp(pb_env, "0") != 0)) {
        px = sb_image_decode_thumb_rgba(SWITCHBLADE_THUMB_MINI, (const uint8_t *)p_gif, strlen(p_gif), 64, 64, 0, 1.0f, &ow, &oh);
        CHECK(px && ow == 64 && oh == 64);
        mid = px + (32u * 64u + 32u) * 4u;
        CHECK(mid[0] == 0u && mid[1] == 255u && mid[2] == 0u && mid[3] == 255u);
        free(px);
    }

    unlink(p_red); unlink(p_semi); unlink(p_big); unlink(p_link); unlink(p_fifo);
    unlink(p_wide); unlink(p_mp); unlink(p_svg); unlink(p_gif); unlink(p_gif_big);
}

// The walkthrough's app icon is drawn, not read: bone or black ground, red active window, clear margin, no other name accepted.
static void test_own_icon(void) {
    const char *slugs[2] = {"vamp", "velvet"};
    const char *names[2] = {ORLOK_ICON_VAMP, ORLOK_ICON_VELVET};
    uint8_t path[32];
    const uint8_t *vamp = (const uint8_t *)"vamp-blood"; // its first four bytes are "vamp"
    CHECK(orlok_icon_path(vamp, 10u, path, sizeof(path)) == 0u);
    CHECK(orlok_icon_path(vamp, 4u, path, strlen(ORLOK_ICON_VAMP) - 1u) == 0u);
    CHECK(orlok_icon_path(NULL, 4u, path, sizeof(path)) == 0u && orlok_icon_path(vamp, 4u, NULL, sizeof(path)) == 0u);
    uint16_t ow = 0, oh = 0;
    for (size_t i = 0u; i < 2u; i++) {
        CHECK(orlok_icon_path((const uint8_t *)slugs[i], strlen(slugs[i]), path, sizeof(path)) == strlen(names[i]));
        CHECK(memcmp(path, names[i], strlen(names[i])) == 0);
        uint8_t *px = sb_image_decode_thumb_rgba(
            SWITCHBLADE_THUMB_CARD, (const uint8_t *)names[i], strlen(names[i]), 64, 64, 0, 1.0f, &ow, &oh);
        CHECK(px && ow == 64 && oh == 64);
        CHECK(px[(12u * 64u) * 4u + 3u] == 0u);
        const uint8_t *g = px + (12u * 64u + 50u) * 4u; // the ground right of the lid
        CHECK(g[3] == 255u && (i == 0u ? g[0] > 200u && g[2] > 200u : g[0] < 64u && g[2] < 64u));
        const uint8_t *a = px + (22u * 64u + 38u) * 4u; // the active window
        CHECK(a[0] > 180u && a[1] < 100u && a[2] < 110u && a[3] == 255u);
        free(px);
    }
    const char *other = ORLOK_ICON_PREFIX "blood";
    CHECK(!sb_image_decode_thumb_rgba(
        SWITCHBLADE_THUMB_CARD, (const uint8_t *)other, strlen(other), 64, 64, 0, 1.0f, &ow, &oh));
}

static void test_cache_lru_and_async(const char *dir) {
    char pa[512], pb[512], pc[512], pmiss[512];
    snprintf(pa, sizeof(pa), "%s/a.png", dir);
    snprintf(pb, sizeof(pb), "%s/b.png", dir);
    snprintf(pc, sizeof(pc), "%s/c.png", dir);
    snprintf(pmiss, sizeof(pmiss), "%s/miss.png", dir);
    write_solid_png(pa, 32, 32, 1.0, 0.0, 0.0, 1.0);
    write_solid_png(pb, 32, 32, 0.0, 1.0, 0.0, 1.0);
    write_solid_png(pc, 32, 32, 0.0, 0.0, 1.0, 1.0);

    // Budget fits exactly two 64x64 RGBA8 mini thumbnails (32 KiB).
    MockGpu mg = { 0 };
    SbThumbOps ops = { .ctx = &mg, .upload = mock_upload, .release = mock_release, .wake = mock_wake };
    const size_t one_mini = 64u * 64u * 4u;
    SbThumbCache *tc = sb_thumb_create(&ops, true, 2u * one_mini);
    CHECK(tc != NULL);

    uint64_t ha = sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pa, strlen(pa), 320, 320, 0, 2.0f);
    uint64_t hb = sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pb, strlen(pb), 320, 320, 0, 2.0f);
    CHECK((ha & 0xFFFFFFFFu) == 1u && ((ha >> 32) & 0xFFFFu) == 64u && ((ha >> 48) & 0xFFFFu) == 64u);
    CHECK((hb & 0xFFFFFFFFu) == 2u);
    CHECK(mg.uploads == 2u && sb_thumb_used_slots(tc) == 2u && sb_thumb_used_bytes(tc) == 2u * one_mini);

    // Touch A (cache hit, no upload), then insert C -> B (slot 2) must be LRU-evicted.
    CHECK(sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pa, strlen(pa), 320, 320, 0, 2.0f) == ha);
    CHECK(mg.uploads == 2u);
    uint64_t hc = sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pc, strlen(pc), 320, 320, 0, 2.0f);
    CHECK((hc & 0xFFFFFFFFu) == 2u);
    CHECK(mg.releases == 1u && mg.last_released_slot == 2u && mg.destroy_now_releases == 0u);
    CHECK(sb_thumb_used_slots(tc) == 2u && sb_thumb_used_bytes(tc) == 2u * one_mini);

    // Negative cache cleared by evict(path).
    CHECK(sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pmiss, strlen(pmiss), 320, 320, 0, 1.0f) == 0u);
    write_solid_png(pmiss, 16, 16, 1.0, 1.0, 0.0, 1.0);
    CHECK(sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pmiss, strlen(pmiss), 320, 320, 0, 1.0f) == 0u);
    (void)sb_thumb_evict(tc, (const uint8_t *)pmiss, strlen(pmiss));
    CHECK(sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pmiss, strlen(pmiss), 320, 320, 0, 1.0f) != 0u);

    // Hidden-window release drops all slots immediately with destroy_now = true.
    sb_thumb_release_hidden(tc);
    CHECK(sb_thumb_used_slots(tc) == 0u && sb_thumb_used_bytes(tc) == 0u);
    CHECK(mg.destroy_now_releases == 2u);
    CHECK(!mg.live[1] && !mg.live[2]);

    // Re-resolving after hide re-uploads cleanly.
    uint32_t before = mg.uploads;
    CHECK(sb_thumb_resolve(tc, SWITCHBLADE_THUMB_MINI, (const uint8_t *)pa, strlen(pa), 320, 320, 0, 2.0f) != 0u);
    CHECK(mg.uploads == before + 1u);
    CHECK(sb_thumb_evict(tc, (const uint8_t *)pa, strlen(pa)) == 1u);
    CHECK(sb_thumb_used_slots(tc) == 0u);
    sb_thumb_destroy(tc);

    // Async (live) worker: miss returns 0, worker wakes, sync uploads, next resolve hits.
    MockGpu ag = { 0 };
    SbThumbOps aops = { .ctx = &ag, .upload = mock_upload, .release = mock_release, .wake = mock_wake };
    SbThumbCache *atc = sb_thumb_create(&aops, false, 0u);
    CHECK(atc != NULL);
    CHECK(sb_thumb_resolve(atc, SWITCHBLADE_THUMB_CARD, (const uint8_t *)pa, strlen(pa), 80u * 16u, 60u * 16u, 8u * 16u, 1.5f) == 0u);
    for (int i = 0; i < 2000 && atomic_load(&ag.wakes) == 0; i++) usleep(1000);
    CHECK(atomic_load(&ag.wakes) >= 1);
    sb_thumb_sync(atc);
    uint64_t hcard = sb_thumb_resolve(atc, SWITCHBLADE_THUMB_CARD, (const uint8_t *)pa, strlen(pa), 80u * 16u, 60u * 16u, 8u * 16u, 1.5f);
    CHECK((hcard & 0xFFFFFFFFu) == 1u);
    CHECK(((hcard >> 32) & 0xFFFFu) == 120u && ((hcard >> 48) & 0xFFFFu) == 90u);
    sb_thumb_release_hidden(atc);
    CHECK(sb_thumb_used_slots(atc) == 0u && ag.destroy_now_releases == 1u);
    sb_thumb_destroy(atc);

    unlink(pa); unlink(pb); unlink(pc); unlink(pmiss);
}

#ifdef SB_TEST_WGPU
static void test_wgpu_render(const char *dir) {
    Gui2LinuxSurfaceDesc sd = { .kind = GUI2_LINUX_SURFACE_HEADLESS };
    Gui2LinuxGpu *g = gui2_linux_gpu_create(&sd, 64u, 64u, 2.0f, false);
    CHECK(g != NULL);

    uint8_t red[4 * 4 * 4], blue[4 * 4 * 4];
    for (int i = 0; i < 16; i++) {
        red[i * 4 + 0] = 255; red[i * 4 + 1] = 0; red[i * 4 + 2] = 0; red[i * 4 + 3] = 255;
        blue[i * 4 + 0] = 0; blue[i * 4 + 1] = 0; blue[i * 4 + 2] = 255; blue[i * 4 + 3] = 255;
    }
    CHECK(gui2_linux_gpu_upload_image(g, 0, red, 8, 4, 4) == 0u); // short buffer rejected
    uint32_t id_red = gui2_linux_gpu_upload_image(g, 0, red, sizeof(red), 4, 4);
    uint32_t id_blue = gui2_linux_gpu_upload_image(g, 0, blue, sizeof(blue), 4, 4);
    CHECK(id_red == 1u && id_blue == 2u);

    ClipRect rclip = {
        .rect = (blood_f32x4){ 8.0f, 8.0f, 40.0f, 40.0f },
        .radii = (blood_f32x4){ 12.0f, 12.0f, 12.0f, 12.0f },
    };
    ImageInst insts[4];
    memset(insts, 0, sizeof(insts));
    // 0: base red with rounded clip at (8,8,40,40) r=12
    insts[0].rect = (blood_f32x4){ 8.0f, 8.0f, 40.0f, 40.0f };
    insts[0].uv = (blood_f32x4){ 0.0f, 0.0f, 1.0f, 1.0f };
    insts[0].tint = (blood_f16x4){ (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f };
    insts[0].image = id_red;
    insts[0].flags = 32u | (0u << 16);
    // 1: out-of-bounds clip index -> must fail closed (never drawn)
    insts[1] = insts[0];
    insts[1].rect = (blood_f32x4){ 0.0f, 0.0f, 64.0f, 64.0f };
    insts[1].flags = 32u | (9u << 16);
    // 2: overlay blue at (24,24,16,16) clipped to (24,24,8,16) -> draws over red on left half only
    insts[2].rect = (blood_f32x4){ 24.0f, 24.0f, 16.0f, 16.0f };
    insts[2].clip = (blood_f32x4){ 24.0f, 24.0f, 8.0f, 16.0f };
    insts[2].uv = (blood_f32x4){ 0.0f, 0.0f, 1.0f, 1.0f };
    insts[2].tint = (blood_f16x4){ (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f };
    insts[2].image = id_blue;
    insts[2].flags = 4u; // QUAD_OVERLAY
    // 3: semi-transparent red at (52,52,8,8) with tint alpha 0.5
    insts[3].rect = (blood_f32x4){ 52.0f, 52.0f, 8.0f, 8.0f };
    insts[3].uv = (blood_f32x4){ 0.0f, 0.0f, 1.0f, 1.0f };
    insts[3].tint = (blood_f16x4){ (_Float16)0.5f, (_Float16)0.5f, (_Float16)0.5f, (_Float16)0.5f };
    insts[3].image = id_red;

    CHECK(gui2_linux_gpu_render(g, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, insts, 4, &rclip, 1, false) > 0u);
    uint8_t *bgra = (uint8_t *)calloc(128u * 128u * 4u, 1u);
    CHECK(bgra && gui2_linux_gpu_read_pixels(g, bgra, 128u * 128u * 4u) == 128u * 128u * 4u);

    // At 2x scale: (9,9) pt -> (18,18) px is inside AABB but outside r=12 corner -> transparent.
    const uint8_t *corner = bgra + (18u * 128u + 18u) * 4u;
    CHECK(corner[3] == 0u);
    // (20,20) pt -> (40,40) px is solid red (BGRA: B=0, G=0, R=255, A=255).
    const uint8_t *p_red = bgra + (40u * 128u + 40u) * 4u;
    CHECK(p_red[2] >= 250u && p_red[1] <= 5u && p_red[0] <= 5u && p_red[3] >= 250u);
    // (28,30) pt -> (56,60) px is overlay blue.
    const uint8_t *p_blue = bgra + (60u * 128u + 56u) * 4u;
    CHECK(p_blue[0] >= 250u && p_blue[1] <= 5u && p_blue[2] <= 5u && p_blue[3] >= 250u);
    // (36,30) pt -> (72,60) px is outside overlay clip -> still base red.
    const uint8_t *p_clipped = bgra + (60u * 128u + 72u) * 4u;
    CHECK(p_clipped[2] >= 250u && p_clipped[0] <= 5u && p_clipped[3] >= 250u);
    // (56,56) pt -> (112,112) px has alpha ~128.
    const uint8_t *p_half = bgra + (112u * 128u + 112u) * 4u;
    CHECK(p_half[3] >= 120u && p_half[3] <= 136u);

    // End-to-end resolve_thumb -> render -> release_hidden -> re-resolve.
    char pg[512];
    snprintf(pg, sizeof(pg), "%s/green.png", dir);
    write_solid_png(pg, 32, 32, 0.0, 1.0, 0.0, 1.0);
    uint64_t ht = gui2_linux_gpu_resolve_thumb(g, 1u, SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)pg, strlen(pg), 64u * 16u, 64u * 16u, 0u, 2.0f);
    CHECK((ht & 0xFFFFFFFFu) != 0u);
    ImageInst ti = { 0 };
    ti.rect = (blood_f32x4){ 16.0f, 16.0f, 32.0f, 32.0f };
    ti.uv = (blood_f32x4){ 0.0f, 0.0f, 1.0f, 1.0f };
    ti.tint = (blood_f16x4){ (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f, (_Float16)1.0f };
    ti.image = (uint32_t)(ht & 0xFFFFFFFFu);
    CHECK(gui2_linux_gpu_render(g, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, &ti, 1, NULL, 0, false) > 0u);
    CHECK(gui2_linux_gpu_read_pixels(g, bgra, 128u * 128u * 4u) == 128u * 128u * 4u);
    const uint8_t *p_grn = bgra + (64u * 128u + 64u) * 4u;
    CHECK(p_grn[1] >= 250u && p_grn[0] <= 5u && p_grn[2] <= 5u && p_grn[3] >= 250u);

    gui2_linux_gpu_release_hidden(g);
    CHECK(gui2_linux_gpu_render(g, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, &ti, 1, NULL, 0, false) > 0u);
    CHECK(gui2_linux_gpu_read_pixels(g, bgra, 128u * 128u * 4u) == 128u * 128u * 4u);
    CHECK(bgra[(64u * 128u + 64u) * 4u + 3u] == 0u); // freed thumb slot draws nothing

    ht = gui2_linux_gpu_resolve_thumb(g, 1u, SWITCHBLADE_THUMB_PREVIEW, (const uint8_t *)pg, strlen(pg), 64u * 16u, 64u * 16u, 0u, 2.0f);
    CHECK((ht & 0xFFFFFFFFu) != 0u);
    ti.image = (uint32_t)(ht & 0xFFFFFFFFu);
    CHECK(gui2_linux_gpu_render(g, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, &ti, 1, NULL, 0, false) > 0u);
    CHECK(gui2_linux_gpu_read_pixels(g, bgra, 128u * 128u * 4u) == 128u * 128u * 4u);
    CHECK(bgra[(64u * 128u + 64u) * 4u + 1u] >= 250u);

    unlink(pg);
    free(bgra);
    gui2_linux_gpu_destroy(g);
}
#endif

int main(void) {
    char tmpl[] = "/tmp/sb-img-test-XXXXXX";
    char *dir = mkdtemp(tmpl);
    CHECK(dir != NULL);
    test_decode_and_guards(dir);
    test_own_icon();
    test_cache_lru_and_async(dir);
#ifdef SB_TEST_WGPU
    test_wgpu_render(dir);
#endif
    CHECK(rmdir(dir) == 0);
    printf("image_linux_test: ok\n");
    return 0;
}
