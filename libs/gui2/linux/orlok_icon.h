#pragma once

// Orlok's app icon as shapes, so the walkthrough shows it from any binary with no file to find.
// The same drawing as assets/icons/vamp.png and velvet.png, tile margin included, in 1024 units, without
// their soft shadow.
#include <cairo/cairo.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ORLOK_ICON_PREFIX "orlok-icon:"

static const int16_t orlok_icon_left[][2] = {
    {379, 141}, {373, 144}, {360, 155}, {213, 349}, {206, 364}, {205, 371}, {205, 385}, {336, 854}, {338, 858},
    {348, 874}, {356, 879}, {374, 886}, {379, 886}, {477, 886}, {484, 884}, {489, 879}, {491, 872}, {491, 152},
    {489, 145}, {484, 140}, {477, 138}, {396, 138},
};
static const int16_t orlok_icon_active[][2] = {
    {818, 388}, {819, 371}, {818, 364}, {811, 349}, {662, 153}, {651, 144}, {645, 141}, {628, 138}, {547, 138},
    {540, 140}, {535, 145}, {533, 152}, {533, 456}, {535, 463}, {540, 468}, {547, 470}, {784, 470}, {793, 467},
    {798, 460},
};
static const int16_t orlok_icon_lower[][2] = {
    {645, 886}, {650, 886}, {668, 879}, {676, 874}, {686, 858}, {688, 854}, {778, 530}, {779, 524}, {776, 518},
    {771, 514}, {764, 512}, {547, 512}, {540, 514}, {535, 519}, {533, 527}, {533, 872}, {535, 879}, {540, 884},
    {547, 886},
};

// Fill the current path, or paint everywhere for a ground, from one color at y0 down to another at y1.
static inline void orlok_icon_shade(cairo_t *cr, double y0, double y1, uint32_t top, uint32_t bottom, bool ground) {
    cairo_pattern_t *p = cairo_pattern_create_linear(0.0, y0, 0.0, y1);
    cairo_pattern_add_color_stop_rgb(p, 0.0, (double)(top >> 16) / 255.0, (double)((top >> 8) & 255u) / 255.0, (double)(top & 255u) / 255.0);
    cairo_pattern_add_color_stop_rgb(p, 1.0, (double)(bottom >> 16) / 255.0, (double)((bottom >> 8) & 255u) / 255.0, (double)(bottom & 255u) / 255.0);
    cairo_set_source(cr, p);
    if (ground) cairo_paint(cr); else cairo_fill(cr);
    cairo_pattern_destroy(p);
}

static inline void orlok_icon_outline(cairo_t *cr, const int16_t (*p)[2], size_t n) {
    cairo_move_to(cr, p[0][0], p[0][1]);
    for (size_t i = 1u; i < n; i++) cairo_line_to(cr, p[i][0], p[i][1]);
    cairo_close_path(cr);
}

#define ORLOK_ICON_VAMP ORLOK_ICON_PREFIX "vamp"     // black coffin on bone
#define ORLOK_ICON_VELVET ORLOK_ICON_PREFIX "velvet" // bone coffin on black

static inline bool orlok_icon_known(const char *name) {
    return strcmp(name, ORLOK_ICON_VAMP) == 0 || strcmp(name, ORLOK_ICON_VELVET) == 0;
}

// Write the name that draws `slug` and return its length, or 0 for a NULL, an unknown slug or too small a buffer.
static inline uint64_t orlok_icon_path(const uint8_t *slug, uint64_t slug_len, uint8_t *out, uint64_t out_cap) {
    if (!slug || !out) return 0u;
    const char *name = NULL;
    if (slug_len == 4u && memcmp(slug, "vamp", 4u) == 0) name = ORLOK_ICON_VAMP;
    if (slug_len == 6u && memcmp(slug, "velvet", 6u) == 0) name = ORLOK_ICON_VELVET;
    const size_t n = name ? strlen(name) : 0u;
    if (n == 0u || n > out_cap) return 0u;
    memcpy(out, name, n);
    return n;
}

// Draw a known icon, px wide and high, at the origin.
static inline void orlok_icon_draw(cairo_t *cr, const char *name, uint32_t px) {
    const bool velvet = strcmp(name, ORLOK_ICON_VELVET) == 0;
    const double pi = 3.141592653589793, r = 230.0, s = (double)px / 1024.0 * 0.8047;
    cairo_save(cr);
    cairo_translate(cr, (double)px * 0.5, (double)px * 0.5);
    cairo_scale(cr, s, s);
    cairo_translate(cr, -512.0, -512.0);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 1024.0 - r, r, r, -pi * 0.5, 0.0);
    cairo_arc(cr, 1024.0 - r, 1024.0 - r, r, 0.0, pi * 0.5);
    cairo_arc(cr, r, 1024.0 - r, r, pi * 0.5, pi);
    cairo_arc(cr, r, r, r, pi, pi * 1.5);
    cairo_close_path(cr);
    cairo_clip(cr);
    orlok_icon_shade(cr, 0.0, 1024.0, velvet ? 0x2B2A2Eu : 0xF7F5EFu, velvet ? 0x0B0A0Cu : 0xD3CFC3u, true);
#define ORLOK_SHAPE(p) orlok_icon_outline(cr, p, sizeof(p) / sizeof(p[0]))
    ORLOK_SHAPE(orlok_icon_left);
    ORLOK_SHAPE(orlok_icon_lower);
    orlok_icon_shade(cr, 138.0, 886.0, velvet ? 0xFFFFFFu : 0x343338u, velvet ? 0xDDDAD0u : 0x121114u, false);
    ORLOK_SHAPE(orlok_icon_active);
    orlok_icon_shade(cr, 138.0, 470.0, 0xF23A52u, 0xBE1230u, false);
#undef ORLOK_SHAPE
    cairo_restore(cr);
}
