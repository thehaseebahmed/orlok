// Lazy, power-of-two growable R8 glyph atlas helpers (shared by text_linux.c and wgpu_linux*.c).
#pragma once

#include "gui2_linux.h"
#include <stdlib.h>
#include <string.h>

#define SB_GLYPH_ATLAS_INIT_DIM 512u
#define SB_ICON_ATLAS_INIT_W    512u
#define SB_ICON_ATLAS_INIT_H    256u

// Current allocated side length of the glyph atlas in pixels (0 before the first rasterized glyph).
uint32_t sb_text_atlas_dim(const Gui2LinuxText *t);

static inline uint32_t sb_atlas_next_pow2(uint32_t need, uint32_t min_dim, uint32_t max_dim) {
    uint32_t d = min_dim;
    while (d < need && d < max_dim) d *= 2u;
    return d > max_dim ? max_dim : d;
}

// Rescale normalized UVs of already-emitted GlyphInsts after a power-of-two atlas dimension change.
// Multiplying by a power-of-two ratio is exact in IEEE 754 binary16 (exponent shift only).
static inline void sb_atlas_rescale_uvs(GlyphInst *insts, uint32_t start, uint32_t end,
                                        float sx, float sy) {
    if (!insts || start >= end || (sx == 1.0f && sy == 1.0f)) return;
    for (uint32_t i = start; i < end; i++) {
        insts[i].uv_pos[0]  = (_Float16)((float)insts[i].uv_pos[0]  * sx);
        insts[i].uv_pos[1]  = (_Float16)((float)insts[i].uv_pos[1]  * sy);
        insts[i].uv_size[0] = (_Float16)((float)insts[i].uv_size[0] * sx);
        insts[i].uv_size[1] = (_Float16)((float)insts[i].uv_size[1] * sy);
    }
}

// Grow (or lazily allocate) a square R8 atlas to new_dim, preserving existing pixels at their
// exact (x, y) coordinates so cached GlyphEntry pixel rects remain valid.
static inline bool sb_r8_atlas_grow(uint8_t **io_pixels, uint32_t *io_dim, uint32_t new_dim) {
    uint32_t old_dim = *io_dim;
    if (new_dim <= old_dim) return *io_pixels != NULL;
    uint8_t *buf = (uint8_t *)calloc((size_t)new_dim * new_dim, 1u);
    if (!buf) return false;
    if (*io_pixels && old_dim > 0u) {
        for (uint32_t r = 0; r < old_dim; r++) {
            memcpy(buf + (size_t)r * new_dim, *io_pixels + (size_t)r * old_dim, old_dim);
        }
        free(*io_pixels);
    }
    *io_pixels = buf;
    *io_dim = new_dim;
    return true;
}

// Reserve a (gw x gh) slot using shelf packing, allocating lazily at SB_GLYPH_ATLAS_INIT_DIM and
// doubling up to max_dim before reporting *out_full = true. Does not advance pen_x/pen_y/shelf_h;
// the caller commits them once rasterization succeeds.
static inline bool sb_r8_atlas_reserve(
    uint8_t **io_pixels, uint32_t *io_dim, uint32_t max_dim,
    uint32_t pen_x, uint32_t pen_y, uint32_t shelf_h,
    uint32_t gw, uint32_t gh,
    uint32_t *out_px, uint32_t *out_py, uint32_t *out_sh,
    bool *out_grew, bool *out_full
) {
    if (out_grew) *out_grew = false;
    if (out_full) *out_full = false;
    if (gw + 3u > max_dim || gh + 3u > max_dim) return false;
    uint32_t dim = *io_dim;
    if (dim == 0u || !*io_pixels) {
        uint32_t need = gw > gh ? gw : gh;
        uint32_t init_dim = sb_atlas_next_pow2(need + 3u, SB_GLYPH_ATLAS_INIT_DIM, max_dim);
        if (!sb_r8_atlas_grow(io_pixels, io_dim, init_dim)) return false;
        dim = *io_dim;
        if (out_grew) *out_grew = true;
    }
    for (;;) {
        uint32_t px = pen_x, py = pen_y, sh = shelf_h;
        if (px + gw + 2u >= dim) { px = 1u; py += sh + 2u; sh = 0u; }
        if (px + gw + 2u < dim && py + gh + 2u < dim) {
            *out_px = px;
            *out_py = py;
            *out_sh = sh;
            return true;
        }
        if (dim >= max_dim) {
            if (out_full) *out_full = true;
            return false;
        }
        uint32_t next_dim = dim * 2u > max_dim ? max_dim : dim * 2u;
        if (!sb_r8_atlas_grow(io_pixels, io_dim, next_dim)) return false;
        dim = *io_dim;
        if (out_grew) *out_grew = true;
    }
}

// Current allocated dimensions of the CPU BGRA8 icon atlas in pixels (0x0 before the first icon).
void sb_icon_atlas_size(const Gui2LinuxIcon *ic, uint32_t *out_w, uint32_t *out_h);

// Grow (or lazily allocate) a BGRA8 atlas to at least (new_w x new_h), preserving existing pixels
// at their exact (x, y) coordinates so cached IconEntry pixel rects remain valid.
static inline bool sb_bgra_atlas_grow(uint8_t **io_pixels, uint32_t *io_w, uint32_t *io_h,
                                      uint32_t new_w, uint32_t new_h) {
    uint32_t old_w = *io_w, old_h = *io_h;
    if (new_w < old_w) new_w = old_w;
    if (new_h < old_h) new_h = old_h;
    if (new_w == old_w && new_h == old_h) return *io_pixels != NULL;
    if (new_w == 0u || new_h == 0u) return false;
    uint8_t *buf = (uint8_t *)calloc((size_t)new_w * new_h * 4u, 1u);
    if (!buf) return false;
    if (*io_pixels && old_w > 0u && old_h > 0u) {
        size_t old_row = (size_t)old_w * 4u;
        size_t new_row = (size_t)new_w * 4u;
        for (uint32_t r = 0; r < old_h; r++) {
            memcpy(buf + (size_t)r * new_row, *io_pixels + (size_t)r * old_row, old_row);
        }
        free(*io_pixels);
    }
    *io_pixels = buf;
    *io_w = new_w;
    *io_h = new_h;
    return true;
}

// Reserve an (iw x ih) BGRA8 slot using shelf packing, allocating lazily at
// SB_ICON_ATLAS_INIT_W x SB_ICON_ATLAS_INIT_H (512x256) and doubling dimensions up to
// max_dim x max_dim in a single reallocation before reporting *out_full = true.
static inline bool sb_bgra_atlas_reserve(
    uint8_t **io_pixels, uint32_t *io_w, uint32_t *io_h, uint32_t max_dim,
    uint32_t pen_x, uint32_t pen_y, uint32_t shelf_h,
    uint32_t iw, uint32_t ih,
    uint32_t *out_px, uint32_t *out_py, uint32_t *out_sh,
    bool *out_grew, bool *out_full
) {
    if (out_grew) *out_grew = false;
    if (out_full) *out_full = false;
    if (iw + 3u >= max_dim || ih + 3u >= max_dim) return false;
    uint32_t tw = (*io_pixels && *io_w > 0u) ? *io_w : sb_atlas_next_pow2(iw + 4u, SB_ICON_ATLAS_INIT_W, max_dim);
    uint32_t th = (*io_pixels && *io_h > 0u) ? *io_h : sb_atlas_next_pow2(ih + 4u, SB_ICON_ATLAS_INIT_H, max_dim);
    uint32_t px = 0u, py = 0u, sh = 0u;
    for (;;) {
        px = pen_x; py = pen_y; sh = shelf_h;
        if (px + iw + 2u >= tw) { px = 1u; py += sh + 2u; sh = 0u; }
        if (px + iw + 2u < tw && py + ih + 2u < th) break;
        if (tw >= max_dim && th >= max_dim) {
            if (out_full) *out_full = true;
            return false;
        }
        if (px + iw + 2u >= tw && tw < max_dim) {
            tw = tw * 2u > max_dim ? max_dim : tw * 2u;
        } else if (th < tw && th < max_dim) {
            th = th * 2u > max_dim ? max_dim : th * 2u;
        } else if (tw < max_dim) {
            tw = tw * 2u > max_dim ? max_dim : tw * 2u;
        } else {
            th = th * 2u > max_dim ? max_dim : th * 2u;
        }
    }
    if (!*io_pixels || tw != *io_w || th != *io_h) {
        if (!sb_bgra_atlas_grow(io_pixels, io_w, io_h, tw, th)) return false;
        if (out_grew) *out_grew = true;
    }
    *out_px = px;
    *out_py = py;
    *out_sh = sh;
    return true;
}
