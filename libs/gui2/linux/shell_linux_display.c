#define _GNU_SOURCE
#include "shell_linux_internal.h"
#include "xdg-shell-client-protocol.h"
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

static void wl_kbd_keymap(void *data, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t size) {
    (void)k; LinuxShell *s = (LinuxShell *)data;
    if (fmt == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 0) {
        char *str = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (str != MAP_FAILED) {
            if (s->xkb_st) { xkb_state_unref(s->xkb_st); s->xkb_st = NULL; }
            if (s->xkb_map) { xkb_keymap_unref(s->xkb_map); s->xkb_map = NULL; }
            s->xkb_map = xkb_keymap_new_from_string(s->xkb_ctx, str, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            if (s->xkb_map) s->xkb_st = xkb_state_new(s->xkb_map);
            sb_sh_xkb_compose_reset(s);
            munmap(str, size);
        }
    }
    close(fd);
}
static void wl_kbd_enter(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf, struct wl_array *ks) {
    (void)k;(void)ser;(void)sf;(void)ks;
    LinuxShell *s = (LinuxShell *)d;
    sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_FOCUS, .t_ns = sb_sh_mono_ns() });
}
static void wl_kbd_leave(void *d, struct wl_keyboard *k, uint32_t ser, struct wl_surface *sf) {
    (void)k;(void)ser;(void)sf;
    LinuxShell *s = (LinuxShell *)d;
    s->rep_active = false;
    sb_sh_xkb_compose_reset(s);
    // Focus-loss auto-hide in daemon mode (guarded by 250ms grace after show so initial compositor handshake stays stable)
    if (s->daemon_mode && s->visible && (sb_sh_mono_ns() - s->shown_at_ns) > 250000000uLL) {
        sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_BLUR, .t_ns = sb_sh_mono_ns() });
    }
}
static void wl_kbd_key(void *data, struct wl_keyboard *k, uint32_t ser, uint32_t t, uint32_t key, uint32_t state) {
    (void)k;(void)ser;(void)t;
    LinuxShell *s = (LinuxShell *)data;
    uint32_t kc = key + 8u;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        sb_sh_push_xkb_key(s, kc, 0, false);
        if (s->xkb_map && s->rep_rate_hz > 0 && xkb_keymap_key_repeats(s->xkb_map, kc)) {
            s->rep_active = true;
            s->rep_kc_xkb = kc;
            int32_t dl = s->rep_delay_ms > 0 ? s->rep_delay_ms : 350;
            s->rep_next_ns = sb_sh_mono_ns() + (uint64_t)dl * 1000000uLL;
        }
    } else if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (s->rep_active && s->rep_kc_xkb == kc) s->rep_active = false;
    }
}
static void wl_kbd_mods(void *data, struct wl_keyboard *k, uint32_t ser, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)k;(void)ser; LinuxShell *s = (LinuxShell *)data;
    if (s->xkb_st) xkb_state_update_mask(s->xkb_st, dep, lat, lock, 0, 0, grp);
}
static void wl_kbd_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    (void)k; LinuxShell *s = (LinuxShell *)d;
    // Per wl_keyboard::repeat_info, rate == 0 explicitly disables key repeat.
    s->rep_rate_hz = rate >= 0 ? rate : 0;
    s->rep_delay_ms = delay > 0 ? delay : 350;
}
static const struct wl_keyboard_listener kbd_l = {
    .keymap = wl_kbd_keymap, .enter = wl_kbd_enter, .leave = wl_kbd_leave,
    .key = wl_kbd_key, .modifiers = wl_kbd_mods, .repeat_info = wl_kbd_repeat,
};

static void wl_ptr_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y) {
    (void)p;(void)s;(void)sf; LinuxShell *sh = (LinuxShell *)d; sh->ptr_x = wl_fixed_to_double(x); sh->ptr_y = wl_fixed_to_double(y);
    double inv_ui = (sh->ui_scale > 0.0f) ? (1.0 / (double)sh->ui_scale) : 1.0;
    sb_sh_push_ev(sh, (HostEvent){ .kind = GUI2_EV_MOVE, .a = (int32_t)lround(sh->ptr_x * inv_ui * 16.0), .b = (int32_t)lround(sh->ptr_y * inv_ui * 16.0), .t_ns = sb_sh_mono_ns() });
}
static void wl_ptr_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf) { (void)d;(void)p;(void)s;(void)sf; }
static void wl_ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)p;(void)t; LinuxShell *sh = (LinuxShell *)d; sh->ptr_x = wl_fixed_to_double(x); sh->ptr_y = wl_fixed_to_double(y);
    double inv_ui = (sh->ui_scale > 0.0f) ? (1.0 / (double)sh->ui_scale) : 1.0;
    sb_sh_push_ev(sh, (HostEvent){ .kind = GUI2_EV_MOVE, .a = (int32_t)lround(sh->ptr_x * inv_ui * 16.0), .b = (int32_t)lround(sh->ptr_y * inv_ui * 16.0), .t_ns = sb_sh_mono_ns() });
}
static void wl_ptr_btn(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t btn, uint32_t st) {
    (void)p;(void)s;(void)t; LinuxShell *sh = (LinuxShell *)d;
    uint32_t mods = sb_sh_normalize_mods(sb_sh_xkb_mods(sh->xkb_st));
    double inv_ui = (sh->ui_scale > 0.0f) ? (1.0 / (double)sh->ui_scale) : 1.0;
    if (btn == 272u) sb_sh_push_ev(sh, (HostEvent){ .kind = (st == WL_POINTER_BUTTON_STATE_PRESSED ? GUI2_EV_DOWN : GUI2_EV_UP),
                                                    .mods = mods, .a = (int32_t)lround(sh->ptr_x * inv_ui * 16.0), .b = (int32_t)lround(sh->ptr_y * inv_ui * 16.0), .t_ns = sb_sh_mono_ns() });
}
static void wl_ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t ax, wl_fixed_t v) {
    (void)p;(void)t; LinuxShell *sh = (LinuxShell *)d;
    if (ax == WL_POINTER_AXIS_VERTICAL_SCROLL) sb_sh_push_ev(sh, (HostEvent){ .kind = GUI2_EV_SCROLL, .b = (int32_t)(-wl_fixed_to_double(v) * 16.0), .t_ns = sb_sh_mono_ns() });
}
static void wl_ptr_frame(void *d, struct wl_pointer *p) { (void)d;(void)p; }
static void wl_ptr_src(void *d, struct wl_pointer *p, uint32_t s) { (void)d;(void)p;(void)s; }
static void wl_ptr_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d;(void)p;(void)t;(void)a; }
static void wl_ptr_disc(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d;(void)p;(void)a;(void)v; }
static const struct wl_pointer_listener ptr_l = {
    .enter = wl_ptr_enter, .leave = wl_ptr_leave, .motion = wl_ptr_motion, .button = wl_ptr_btn,
    .axis = wl_ptr_axis, .frame = wl_ptr_frame, .axis_source = wl_ptr_src, .axis_stop = wl_ptr_stop, .axis_discrete = wl_ptr_disc,
};

static void wl_out_geom(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp, const char *mk, const char *md, int32_t tr) { (void)d;(void)o;(void)x;(void)y;(void)pw;(void)ph;(void)sp;(void)mk;(void)md;(void)tr; }
static void wl_out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) { (void)d;(void)o;(void)f;(void)w;(void)h;(void)r; }
static void wl_out_done(void *d, struct wl_output *o) { (void)d;(void)o; }
static void wl_out_scale(void *d, struct wl_output *o, int32_t factor) {
    (void)o; LinuxShell *s = (LinuxShell *)d;
    if (factor >= 1 && factor <= 4 && factor > s->wl_out_scale) s->wl_out_scale = factor;
}
static const struct wl_output_listener out_l = { .geometry = wl_out_geom, .mode = wl_out_mode, .done = wl_out_done, .scale = wl_out_scale };

static void wl_seat_caps(void *d, struct wl_seat *st, uint32_t caps) {
    LinuxShell *s = (LinuxShell *)d;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !s->wl_kbd) {
        s->wl_kbd = wl_seat_get_keyboard(st);
        wl_keyboard_add_listener(s->wl_kbd, &kbd_l, s);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && s->wl_kbd) {
        s->rep_active = false;
        if (wl_keyboard_get_version(s->wl_kbd) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) wl_keyboard_release(s->wl_kbd);
        else wl_keyboard_destroy(s->wl_kbd);
        s->wl_kbd = NULL;
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !s->wl_ptr) {
        s->wl_ptr = wl_seat_get_pointer(st);
        wl_pointer_add_listener(s->wl_ptr, &ptr_l, s);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && s->wl_ptr) {
        if (wl_pointer_get_version(s->wl_ptr) >= WL_POINTER_RELEASE_SINCE_VERSION) wl_pointer_release(s->wl_ptr);
        else wl_pointer_destroy(s->wl_ptr);
        s->wl_ptr = NULL;
    }
}
static void wl_seat_name(void *d, struct wl_seat *st, const char *n) { (void)d;(void)st;(void)n; }
static const struct wl_seat_listener seat_l = { .capabilities = wl_seat_caps, .name = wl_seat_name };

static void xdg_ping(void *d, struct xdg_wm_base *b, uint32_t ser) { (void)d; xdg_wm_base_pong(b, ser); }
static const struct xdg_wm_base_listener xdg_base_l = { .ping = xdg_ping };
static void xdg_surf_cfg(void *d, struct xdg_surface *xs, uint32_t ser) {
    LinuxShell *s = (LinuxShell *)d;
    xdg_surface_ack_configure(xs, ser);
    s->configured = true;
}
static const struct xdg_surface_listener xdg_surf_l = { .configure = xdg_surf_cfg };
static void xdg_top_cfg(void *d, struct xdg_toplevel *xt, int32_t w, int32_t h, struct wl_array *st) {
    (void)xt;(void)st; LinuxShell *s = (LinuxShell *)d;
    if (w > 0 && h > 0) {
        float ui_sc = s->ui_scale > 0.0f ? s->ui_scale : 1.0f;
        uint32_t lw = (uint32_t)lroundf((float)w / ui_sc);
        uint32_t lh = (uint32_t)lroundf((float)h / ui_sc);
        if (abs(w - (int32_t)lroundf((float)s->w_pt * ui_sc)) <= 1) lw = s->w_pt;
        if (abs(h - (int32_t)lroundf((float)s->h_pt * ui_sc)) <= 1) lh = s->h_pt;
        if (lw != s->w_pt || lh != s->h_pt) {
            s->w_pt = lw; s->h_pt = lh;
            if (s->gpu) gui2_linux_gpu_resize(s->gpu, s->w_pt, s->h_pt, s->scale);
            sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_RESIZE, .a = (int32_t)(s->w_pt * 16u), .b = (int32_t)(s->h_pt * 16u), .t_ns = sb_sh_mono_ns() });
        }
    }
}
static void xdg_top_close(void *d, struct xdg_toplevel *xt) {
    (void)xt; LinuxShell *s = (LinuxShell *)d;
    if (s->daemon_mode) {
        sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_BLUR, .t_ns = sb_sh_mono_ns() });
    } else {
        s->closed = true;
        sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_QUIT, .t_ns = sb_sh_mono_ns() });
    }
}
static const struct xdg_toplevel_listener xdg_top_l = { .configure = xdg_top_cfg, .close = xdg_top_close };

// GNOME offers neither protocol; there wl-paste and wl-copy take the keyboard to reach the clipboard.
static _Atomic bool g_wl_data_control;

bool gui2_linux_shell_has_data_control(void) { return atomic_load(&g_wl_data_control); }

static void reg_global(void *d, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
    LinuxShell *s = (LinuxShell *)d;
    if (strcmp(iface, wl_compositor_interface.name) == 0) s->wl_comp = wl_registry_bind(reg, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (strcmp(iface, xdg_wm_base_interface.name) == 0) { s->xdg_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, ver < 2 ? ver : 2); xdg_wm_base_add_listener(s->xdg_base, &xdg_base_l, s); }
    else if (strcmp(iface, wl_seat_interface.name) == 0) { s->wl_seat = wl_registry_bind(reg, name, &wl_seat_interface, ver < 5 ? ver : 5); wl_seat_add_listener(s->wl_seat, &seat_l, s); }
    else if (strcmp(iface, wl_output_interface.name) == 0 && !s->wl_out) { s->wl_out = wl_registry_bind(reg, name, &wl_output_interface, ver < 3 ? ver : 3); wl_output_add_listener(s->wl_out, &out_l, s); }
    else if (strcmp(iface, "ext_data_control_manager_v1") == 0 || strcmp(iface, "zwlr_data_control_manager_v1") == 0) atomic_store(&g_wl_data_control, true);
}
static void reg_rem(void *d, struct wl_registry *r, uint32_t n) { (void)d;(void)r;(void)n; }
static const struct wl_registry_listener reg_l = { .global = reg_global, .global_remove = reg_rem };

static void wayland_destroy_window(LinuxShell *s) {
    s->rep_active = false;
    if (s->gpu) gui2_linux_gpu_rebind_surface(s->gpu, NULL, s->w_pt, s->h_pt, s->scale);
    if (s->xdg_top) { xdg_toplevel_destroy(s->xdg_top); s->xdg_top = NULL; }
    if (s->xdg_surf) { xdg_surface_destroy(s->xdg_surf); s->xdg_surf = NULL; }
    if (s->wl_surf) { wl_surface_destroy(s->wl_surf); s->wl_surf = NULL; }
    if (s->wl_dpy) wl_display_flush(s->wl_dpy);
}

static bool wayland_wait_configured(LinuxShell *s, int timeout_ms) {
    uint64_t deadline_ns = sb_sh_mono_ns() + (uint64_t)timeout_ms * 1000000uLL;
    while (!s->configured) {
        if (wl_display_dispatch_pending(s->wl_dpy) < 0) return false;
        if (s->configured) return true;
        int spins = 0;
        while (wl_display_prepare_read(s->wl_dpy) != 0) {
            if (wl_display_dispatch_pending(s->wl_dpy) < 0 || ++spins >= 32) return false;
        }
        if (s->configured) {
            wl_display_cancel_read(s->wl_dpy);
            return true;
        }
        if (wl_display_flush(s->wl_dpy) < 0 && errno != EAGAIN) {
            wl_display_cancel_read(s->wl_dpy);
            return false;
        }
        uint64_t now = sb_sh_mono_ns();
        if (now >= deadline_ns) {
            wl_display_cancel_read(s->wl_dpy);
            break;
        }
        int rem_ms = (int)((deadline_ns - now + 999999uLL) / 1000000uLL);
        struct pollfd pfd = { .fd = wl_display_get_fd(s->wl_dpy), .events = POLLIN };
        int pr = poll(&pfd, 1, rem_ms);
        if (pr > 0 && (pfd.revents & POLLIN)) {
            if (wl_display_read_events(s->wl_dpy) < 0 || wl_display_dispatch_pending(s->wl_dpy) < 0) return false;
        } else {
            wl_display_cancel_read(s->wl_dpy);
            if (pr < 0 && errno == EINTR) continue;
            if (pr > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
            break;
        }
    }
    return s->configured;
}

static bool wayland_create_window(LinuxShell *s) {
    if (s->wl_surf) return true;
    if (!s->wl_dpy || !s->wl_comp || !s->xdg_base) return false;
    int sc_i = (int)roundf(s->base_scale > 0.0f ? s->base_scale : s->scale);
    if (sc_i < 1) sc_i = 1;
    float ui_sc = s->ui_scale > 0.0f ? s->ui_scale : 1.0f;
    int32_t phys_w = (int32_t)lroundf((float)s->w_pt * ui_sc);
    int32_t phys_h = (int32_t)lroundf((float)s->h_pt * ui_sc);
    if (phys_w < 16) phys_w = 16;
    if (phys_h < 16) phys_h = 16;
    s->configured = false;
    s->wl_surf = wl_compositor_create_surface(s->wl_comp);
    if (!s->wl_surf) return false;
    if (sc_i > 1 && wl_surface_get_version(s->wl_surf) >= 3) wl_surface_set_buffer_scale(s->wl_surf, sc_i);
    s->xdg_surf = xdg_wm_base_get_xdg_surface(s->xdg_base, s->wl_surf);
    if (!s->xdg_surf) { wayland_destroy_window(s); return false; }
    xdg_surface_add_listener(s->xdg_surf, &xdg_surf_l, s);
    s->xdg_top = xdg_surface_get_toplevel(s->xdg_surf);
    if (!s->xdg_top) { wayland_destroy_window(s); return false; }
    xdg_toplevel_add_listener(s->xdg_top, &xdg_top_l, s);
    xdg_toplevel_set_title(s->xdg_top, BRAND_NAME);
    xdg_toplevel_set_app_id(s->xdg_top, BRAND_CLI);
    xdg_toplevel_set_min_size(s->xdg_top, phys_w, phys_h);
    xdg_toplevel_set_max_size(s->xdg_top, phys_w, phys_h);
    wl_surface_commit(s->wl_surf);
    if (!wayland_wait_configured(s, 1000)) {
        wayland_destroy_window(s);
        return false;
    }
    return true;
}

static void wayland_cleanup(LinuxShell *s) {
    s->rep_active = false;
    if (s->xdg_top) { xdg_toplevel_destroy(s->xdg_top); s->xdg_top = NULL; }
    if (s->xdg_surf) { xdg_surface_destroy(s->xdg_surf); s->xdg_surf = NULL; }
    if (s->wl_surf) { wl_surface_destroy(s->wl_surf); s->wl_surf = NULL; }
    if (s->wl_kbd) { wl_keyboard_destroy(s->wl_kbd); s->wl_kbd = NULL; }
    if (s->wl_ptr) { wl_pointer_destroy(s->wl_ptr); s->wl_ptr = NULL; }
    if (s->wl_seat) { wl_seat_destroy(s->wl_seat); s->wl_seat = NULL; }
    if (s->wl_out) { wl_output_destroy(s->wl_out); s->wl_out = NULL; }
    if (s->xdg_base) { xdg_wm_base_destroy(s->xdg_base); s->xdg_base = NULL; }
    if (s->wl_comp) { wl_compositor_destroy(s->wl_comp); s->wl_comp = NULL; }
    if (s->wl_reg) { wl_registry_destroy(s->wl_reg); s->wl_reg = NULL; }
    if (s->wl_dpy) { wl_display_disconnect(s->wl_dpy); s->wl_dpy = NULL; }
    sb_sh_xkb_cleanup(s);
}

static void xcb_cleanup(LinuxShell *s) {
    if (s->xcb_cmap && s->xcb_conn) { xcb_free_colormap(s->xcb_conn, s->xcb_cmap); s->xcb_cmap = 0; }
    if (s->xcb_conn) { xcb_disconnect(s->xcb_conn); s->xcb_conn = NULL; }
    s->xcb_win = 0;
    s->xcb_xkb_event_base = 0u;
    s->xcb_xkb_group = 0u;
    s->xcb_xkb_rules_atom = XCB_ATOM_NONE;
    s->xcb_xkb_rules_len = UINT16_MAX;
    sb_sh_xkb_cleanup(s);
}

void sb_sh_display_cleanup(LinuxShell *s) {
    wayland_cleanup(s);
    xcb_cleanup(s);
}

bool sb_sh_try_wayland(LinuxShell *s) {
    s->wl_dpy = wl_display_connect(NULL);
    if (!s->wl_dpy) return false;
    s->wl_out_scale = 1;
    s->rep_rate_hz = 30;
    s->rep_delay_ms = 350;
    s->xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    sb_sh_xkb_compose_init(s);
    s->wl_reg = wl_display_get_registry(s->wl_dpy);
    wl_registry_add_listener(s->wl_reg, &reg_l, s);
    if (wl_display_roundtrip(s->wl_dpy) < 0 || wl_display_roundtrip(s->wl_dpy) < 0 || !s->wl_comp || !s->xdg_base) {
        wayland_cleanup(s);
        return false;
    }

    const char *env_sc = brand_getenv("ORLOK_SCALE", "SWITCHBLADE_SCALE");
    int sc_i = env_sc ? (int)gui2_parse_i64(env_sc, NULL) : s->wl_out_scale;
    if (sc_i < 1) sc_i = 1;
    if (sc_i > 4) sc_i = 4;
    s->base_scale = (float)sc_i;
    s->scale = s->base_scale * (s->ui_scale > 0.0f ? s->ui_scale : 1.0f);

    if (!wayland_create_window(s)) {
        wayland_cleanup(s);
        return false;
    }
    uint32_t bs = (sc_i > 1 && wl_surface_get_version(s->wl_surf) >= 3) ? (uint32_t)sc_i : 1u;
    Gui2LinuxSurfaceDesc sd = { .kind = GUI2_LINUX_SURFACE_WAYLAND, .display_or_conn = s->wl_dpy, .wl_surface = s->wl_surf, .buffer_scale = bs };
    s->gpu = gui2_linux_gpu_create(&sd, s->w_pt, s->h_pt, s->scale, s->light_mode);
    if (!s->gpu) {
        wayland_cleanup(s);
        return false;
    }
    s->kind = GUI2_LINUX_SURFACE_WAYLAND;
    if (s->start_hidden && s->daemon_mode) {
        wayland_destroy_window(s);
        s->visible = false;
    } else {
        s->visible = true;
        s->shown_at_ns = sb_sh_mono_ns();
    }
    return true;
}

static xcb_atom_t xcb_intern(xcb_connection_t *c, const char *name) {
    xcb_intern_atom_cookie_t ck = xcb_intern_atom(c, 0, (uint16_t)strlen(name), name);
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, ck, NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}

static xcb_visualid_t find_xcb_argb32_visual(xcb_screen_t *scr) {
    xcb_depth_iterator_t di = xcb_screen_allowed_depths_iterator(scr);
    for (; di.rem; xcb_depth_next(&di)) {
        if (di.data->depth != 32) continue;
        xcb_visualtype_iterator_t vi = xcb_depth_visuals_iterator(di.data);
        for (; vi.rem; xcb_visualtype_next(&vi)) {
            if (vi.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) return vi.data->visual_id;
        }
    }
    return 0;
}

bool sb_sh_try_xcb(LinuxShell *s) {
    int scr_num = 0;
    s->xcb_conn = xcb_connect(NULL, &scr_num);
    if (!s->xcb_conn || xcb_connection_has_error(s->xcb_conn)) {
        if (s->xcb_conn) { xcb_disconnect(s->xcb_conn); s->xcb_conn = NULL; }
        return false;
    }
    const char *env_sc = brand_getenv("ORLOK_SCALE", "SWITCHBLADE_SCALE");
    int sc_i = env_sc ? (int)gui2_parse_i64(env_sc, NULL) : 1;
    if (sc_i < 1) sc_i = 1;
    if (sc_i > 4) sc_i = 4;
    s->base_scale = (float)sc_i;
    s->scale = s->base_scale * (s->ui_scale > 0.0f ? s->ui_scale : 1.0f);

    const xcb_setup_t *setup = xcb_get_setup(s->xcb_conn);
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(setup);
    for (int i = 0; i < scr_num; i++) xcb_screen_next(&it);
    xcb_screen_t *scr = it.data;
    s->xcb_root = scr->root;

    // Initialize XKB, Compose, and the X11 XKB extension (group bits + live layout reload)
    // without adding any shared-library dependency beyond libxcb and libxkbcommon.
    s->xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    sb_sh_xkb_compose_init(s);
    sb_sh_xcb_xkb_init(s);

    uint16_t pw = (uint16_t)roundf((float)s->w_pt * s->scale);
    uint16_t ph = (uint16_t)roundf((float)s->h_pt * s->scale);
    int16_t cx = (int16_t)((scr->width_in_pixels > pw) ? (scr->width_in_pixels - pw) / 2 : 0);
    int16_t cy = (int16_t)((scr->height_in_pixels > ph) ? (scr->height_in_pixels - ph) / 3 : 0);

    // Prefer 32-bit ARGB TrueColor visual for true transparent rounded squircle corners on X11 compositors
    xcb_visualid_t argb_vis = find_xcb_argb32_visual(scr);
    uint8_t depth = XCB_COPY_FROM_PARENT;
    xcb_visualid_t visual = scr->root_visual;
    uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK;
    uint32_t vals[4];
    uint32_t ev_mask = XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY |
                       XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_BUTTON_PRESS |
                       XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
                       XCB_EVENT_MASK_BUTTON_MOTION | XCB_EVENT_MASK_FOCUS_CHANGE;

    if (argb_vis != 0) {
        depth = 32;
        visual = argb_vis;
        s->xcb_cmap = xcb_generate_id(s->xcb_conn);
        xcb_create_colormap(s->xcb_conn, XCB_COLORMAP_ALLOC_NONE, s->xcb_cmap, scr->root, visual);
        mask = XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP;
        vals[0] = 0;
        vals[1] = 0;
        vals[2] = ev_mask;
        vals[3] = s->xcb_cmap;
    } else {
        vals[0] = scr->black_pixel;
        vals[1] = ev_mask;
    }

    s->xcb_win = xcb_generate_id(s->xcb_conn);
    xcb_create_window(s->xcb_conn, depth, s->xcb_win, scr->root,
                      cx, cy, pw, ph, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual, mask, vals);
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, XCB_ATOM_WM_NAME,
                        XCB_ATOM_STRING, 8, (uint32_t)strlen(BRAND_NAME), BRAND_NAME);
    static const char wm_class[] = BRAND_CLI "\0" BRAND_NAME "\0";
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, XCB_ATOM_WM_CLASS,
                        XCB_ATOM_STRING, 8, (uint32_t)(sizeof(wm_class) - 1u), wm_class);
    xcb_atom_t net_wm_name = xcb_intern(s->xcb_conn, "_NET_WM_NAME");
    xcb_atom_t utf8_string = xcb_intern(s->xcb_conn, "UTF8_STRING");
    if (net_wm_name != XCB_ATOM_NONE && utf8_string != XCB_ATOM_NONE) {
        xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, net_wm_name,
                            utf8_string, 8, (uint32_t)strlen(BRAND_NAME), BRAND_NAME);
    }
    // EWMH §5.13 pairs _NET_WM_PID with WM_CLIENT_MACHINE (no trailing NUL) so
    // X11 window discovery tools (Haunt, xdotool) can identify the process.
    char client_host[256];
    if (gethostname(client_host, sizeof(client_host) - 1u) == 0) {
        client_host[sizeof(client_host) - 1u] = '\0';
        size_t client_host_len = strlen(client_host);
        if (client_host_len > 0u) {
            xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win,
                                XCB_ATOM_WM_CLIENT_MACHINE, XCB_ATOM_STRING, 8,
                                (uint32_t)client_host_len, client_host);
            xcb_atom_t net_wm_pid = xcb_intern(s->xcb_conn, "_NET_WM_PID");
            if (net_wm_pid != XCB_ATOM_NONE) {
                uint32_t pid = (uint32_t)getpid();
                xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, net_wm_pid,
                                    XCB_ATOM_CARDINAL, 32, 1, &pid);
            }
        }
    }

    // Borderless floating dialog + KDE blur-behind hint
    uint32_t motif_hints[5] = { 2u, 0u, 0u, 0u, 0u }; // MWM_HINTS_DECORATIONS = 2, decorations = 0
    xcb_atom_t motif = xcb_intern(s->xcb_conn, "_MOTIF_WM_HINTS");
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, motif, motif, 32, 5, motif_hints);

    xcb_atom_t wt = xcb_intern(s->xcb_conn, "_NET_WM_WINDOW_TYPE");
    xcb_atom_t wtd = xcb_intern(s->xcb_conn, "_NET_WM_WINDOW_TYPE_DIALOG");
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, wt, XCB_ATOM_ATOM, 32, 1, &wtd);

    xcb_atom_t ws = xcb_intern(s->xcb_conn, "_NET_WM_STATE");
    xcb_atom_t states[2] = {
        xcb_intern(s->xcb_conn, "_NET_WM_STATE_ABOVE"),
        xcb_intern(s->xcb_conn, "_NET_WM_STATE_SKIP_TASKBAR"),
    };
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, ws, XCB_ATOM_ATOM, 32, 2, states);

    xcb_atom_t kde_blur = xcb_intern(s->xcb_conn, "_KDE_NET_WM_BLUR_BEHIND_REGION");
    uint32_t blur_rect[4] = { 0, 0, pw, ph };
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, kde_blur, XCB_ATOM_CARDINAL, 32, 4, blur_rect);

    // ICCCM WM_NORMAL_HINTS (18 uint32s): PMinSize (16) | PMaxSize (32) keeps the panel fixed-size.
    uint32_t size_hints[18] = { 0 };
    size_hints[0] = (1u << 4) | (1u << 5);
    size_hints[5] = pw; size_hints[6] = ph;
    size_hints[7] = pw; size_hints[8] = ph;
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18, size_hints);

    s->xcb_net_active = xcb_intern(s->xcb_conn, "_NET_ACTIVE_WINDOW");
    s->xcb_wm_protocols = xcb_intern(s->xcb_conn, "WM_PROTOCOLS");
    s->xcb_wm_delete = xcb_intern(s->xcb_conn, "WM_DELETE_WINDOW");
    xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, s->xcb_wm_protocols, XCB_ATOM_ATOM, 32, 1, &s->xcb_wm_delete);

    if (!(s->start_hidden && s->daemon_mode)) {
        xcb_map_window(s->xcb_conn, s->xcb_win);
        s->visible = true;
        s->shown_at_ns = sb_sh_mono_ns();
    }
    xcb_flush(s->xcb_conn);

    Gui2LinuxSurfaceDesc sd = { .kind = GUI2_LINUX_SURFACE_XCB, .display_or_conn = s->xcb_conn, .xcb_window = s->xcb_win };
    s->gpu = gui2_linux_gpu_create(&sd, s->w_pt, s->h_pt, s->scale, s->light_mode);
    if (!s->gpu) {
        xcb_cleanup(s);
        return false;
    }
    s->kind = GUI2_LINUX_SURFACE_XCB;
    return true;
}

static uint32_t xcb_state_to_mods(uint16_t st) {
    uint32_t m = 0;
    if (st & XCB_MOD_MASK_4) m |= 1u;
    if (st & XCB_MOD_MASK_SHIFT) m |= 2u;
    if (st & XCB_MOD_MASK_1) m |= 4u;
    if (st & XCB_MOD_MASK_CONTROL) m |= 8u;
    return m;
}

static void pump_xcb_events(LinuxShell *s) {
    xcb_generic_event_t *ev = NULL;
    while ((ev = xcb_poll_for_event(s->xcb_conn)) != NULL) {
        uint8_t rt = ev->response_type & ~0x80u;
        if (rt == XCB_CLIENT_MESSAGE) {
            xcb_client_message_event_t *cm = (xcb_client_message_event_t *)ev;
            if (cm->data.data32[0] == s->xcb_wm_delete) {
                if (s->daemon_mode) sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_BLUR, .t_ns = sb_sh_mono_ns() });
                else sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_QUIT, .t_ns = sb_sh_mono_ns() });
            }
        } else if (rt == XCB_MAP_NOTIFY) {
            if (s->visible) {
                xcb_set_input_focus(s->xcb_conn, XCB_INPUT_FOCUS_POINTER_ROOT, s->xcb_win, XCB_CURRENT_TIME);
                xcb_flush(s->xcb_conn);
            }
        } else if (rt == XCB_FOCUS_IN) {
            sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_FOCUS, .t_ns = sb_sh_mono_ns() });
        } else if (rt == XCB_FOCUS_OUT) {
            xcb_focus_out_event_t *fo = (xcb_focus_out_event_t *)ev;
            bool real_blur = (fo->mode == XCB_NOTIFY_MODE_NORMAL || fo->mode == XCB_NOTIFY_MODE_WHILE_GRABBED) &&
                             fo->detail != XCB_NOTIFY_DETAIL_INFERIOR && fo->detail != XCB_NOTIFY_DETAIL_POINTER;
            if (real_blur) sb_sh_xkb_compose_reset(s);
            if (real_blur && s->daemon_mode && s->visible && (sb_sh_mono_ns() - s->shown_at_ns) > 250000000uLL) {
                sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_BLUR, .t_ns = sb_sh_mono_ns() });
            }
        } else if (s->xcb_xkb_event_base != 0u && rt == s->xcb_xkb_event_base) {
            sb_sh_xcb_xkb_handle_event(s, ev);
        } else if (rt == XCB_MAPPING_NOTIFY) {
            xcb_mapping_notify_event_t *mn = (xcb_mapping_notify_event_t *)ev;
            if (mn->request == XCB_MAPPING_KEYBOARD || mn->request == XCB_MAPPING_MODIFIER) {
                sb_sh_xcb_xkb_reload(s, false);
            }
        } else if (rt == XCB_PROPERTY_NOTIFY) {
            xcb_property_notify_event_t *pn = (xcb_property_notify_event_t *)ev;
            if (pn->window == s->xcb_root && s->xcb_xkb_rules_atom != XCB_ATOM_NONE &&
                pn->atom == s->xcb_xkb_rules_atom) {
                sb_sh_xcb_xkb_reload(s, false);
            }
        } else if (rt == XCB_KEY_PRESS) {
            xcb_key_press_event_t *kp = (xcb_key_press_event_t *)ev;
            if (s->xkb_st) {
                uint32_t mask = kp->state & 0xFFu;
                uint32_t locked = mask & (uint32_t)(XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2);
                uint32_t group = ((uint32_t)kp->state >> 13) & 3u;
                xkb_state_update_mask(s->xkb_st, mask & ~locked, 0, locked, 0, 0, group);
                sb_sh_push_xkb_key(s, kp->detail, xcb_state_to_mods(kp->state), true);
            }
        } else if (rt == XCB_MOTION_NOTIFY) {
            xcb_motion_notify_event_t *mn = (xcb_motion_notify_event_t *)ev;
            sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_MOVE, .a = (int32_t)((float)mn->event_x / s->scale * 16.0f),
                                          .b = (int32_t)((float)mn->event_y / s->scale * 16.0f), .t_ns = sb_sh_mono_ns() });
        } else if (rt == XCB_BUTTON_PRESS || rt == XCB_BUTTON_RELEASE) {
            xcb_button_press_event_t *bp = (xcb_button_press_event_t *)ev;
            if (bp->detail == 1) {
                sb_sh_push_ev(s, (HostEvent){ .kind = (rt == XCB_BUTTON_PRESS ? GUI2_EV_DOWN : GUI2_EV_UP),
                                              .mods = sb_sh_normalize_mods(xcb_state_to_mods(bp->state)),
                                              .a = (int32_t)((float)bp->event_x / s->scale * 16.0f),
                                              .b = (int32_t)((float)bp->event_y / s->scale * 16.0f), .t_ns = sb_sh_mono_ns() });
            } else if (rt == XCB_BUTTON_PRESS && (bp->detail == 4 || bp->detail == 5)) {
                sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_SCROLL, .b = (bp->detail == 4 ? 48 * 16 : -48 * 16), .t_ns = sb_sh_mono_ns() });
            }
        }
        free(ev);
    }
}

bool sb_sh_display_show(LinuxShell *s) {
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND) {
        if (!wayland_create_window(s)) return false;
        int sc_i = (int)roundf(s->base_scale > 0.0f ? s->base_scale : 1.0f);
        uint32_t bs = (sc_i > 1 && wl_surface_get_version(s->wl_surf) >= 3) ? (uint32_t)sc_i : 1u;
        Gui2LinuxSurfaceDesc sd = { .kind = GUI2_LINUX_SURFACE_WAYLAND, .display_or_conn = s->wl_dpy, .wl_surface = s->wl_surf, .buffer_scale = bs };
        bool ready = gui2_linux_gpu_rebind_surface(s->gpu, &sd, s->w_pt, s->h_pt, s->scale);
        if (!ready) wayland_destroy_window(s);
        return ready;
    }
    if (s->kind == GUI2_LINUX_SURFACE_XCB && s->xcb_conn) {
        if (s->gpu) gui2_linux_gpu_resize(s->gpu, s->w_pt, s->h_pt, s->scale);
        xcb_map_window(s->xcb_conn, s->xcb_win);
        if (s->xcb_net_active != XCB_ATOM_NONE && s->xcb_root) {
            xcb_client_message_event_t cm = { 0 };
            cm.response_type = XCB_CLIENT_MESSAGE;
            cm.format = 32;
            cm.window = s->xcb_win;
            cm.type = s->xcb_net_active;
            cm.data.data32[0] = 2u; // source indication: pager/launcher
            cm.data.data32[1] = XCB_CURRENT_TIME;
            xcb_send_event(s->xcb_conn, 0, s->xcb_root,
                           XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                           (const char *)&cm);
        }
        xcb_flush(s->xcb_conn);
        return true;
    }
    return false;
}

void sb_sh_display_hide(LinuxShell *s) {
    sb_sh_xkb_compose_reset(s);
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND) {
        wayland_destroy_window(s);
    } else if (s->kind == GUI2_LINUX_SURFACE_XCB && s->xcb_conn) {
        xcb_unmap_window(s->xcb_conn, s->xcb_win);
        xcb_flush(s->xcb_conn);
    }
}

void sb_sh_display_apply_scale(LinuxShell *s) {
    if (s->kind == GUI2_LINUX_SURFACE_XCB && s->xcb_conn && s->xcb_win) {
        uint32_t vals[2] = {
            (uint32_t)lroundf((float)s->w_pt * s->scale),
            (uint32_t)lroundf((float)s->h_pt * s->scale),
        };
        if (vals[0] >= 16u && vals[1] >= 16u) {
            uint32_t size_hints[18] = { 0 };
            size_hints[0] = (1u << 4) | (1u << 5);
            size_hints[5] = vals[0]; size_hints[6] = vals[1];
            size_hints[7] = vals[0]; size_hints[8] = vals[1];
            xcb_change_property(s->xcb_conn, XCB_PROP_MODE_REPLACE, s->xcb_win, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18, size_hints);
            xcb_configure_window(s->xcb_conn, s->xcb_win, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, vals);
            xcb_flush(s->xcb_conn);
        }
    } else if (s->kind == GUI2_LINUX_SURFACE_WAYLAND && s->xdg_top && s->wl_surf) {
        int32_t pw = (int32_t)lroundf((float)s->w_pt * s->ui_scale);
        int32_t ph = (int32_t)lroundf((float)s->h_pt * s->ui_scale);
        if (pw >= 16 && ph >= 16) {
            xdg_toplevel_set_min_size(s->xdg_top, pw, ph);
            xdg_toplevel_set_max_size(s->xdg_top, pw, ph);
            wl_surface_commit(s->wl_surf);
            if (s->wl_dpy) wl_display_flush(s->wl_dpy);
        }
    }
}

void sb_sh_display_flush_present(LinuxShell *s) {
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND && s->wl_dpy) wl_display_flush(s->wl_dpy);
}

void sb_sh_display_pump(LinuxShell *s) {
    // Check Wayland key repeat timer
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND && s->rep_active && s->visible) {
        uint64_t now = sb_sh_mono_ns();
        if (now >= s->rep_next_ns) {
            sb_sh_push_xkb_key(s, s->rep_kc_xkb, 0, false);
            uint64_t interval_ns = 1000000000uLL / (uint64_t)(s->rep_rate_hz > 0 ? s->rep_rate_hz : 30);
            s->rep_next_ns = now + interval_ns;
        }
    }
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND && s->wl_dpy) {
        wl_display_dispatch_pending(s->wl_dpy);
        wl_display_flush(s->wl_dpy);
    } else if (s->kind == GUI2_LINUX_SURFACE_XCB && s->xcb_conn) {
        pump_xcb_events(s);
    }
}

int sb_sh_display_fd(LinuxShell *s) {
    if (s->kind == GUI2_LINUX_SURFACE_WAYLAND && s->wl_dpy) return wl_display_get_fd(s->wl_dpy);
    if (s->kind == GUI2_LINUX_SURFACE_XCB && s->xcb_conn) return xcb_get_file_descriptor(s->xcb_conn);
    return -1;
}

bool sb_sh_wayland_prepare_read(LinuxShell *s) {
    if (s->kind != GUI2_LINUX_SURFACE_WAYLAND || !s->wl_dpy) return false;
    int spins = 0;
    while (wl_display_prepare_read(s->wl_dpy) != 0) {
        if (wl_display_dispatch_pending(s->wl_dpy) < 0 || ++spins >= 32) return false;
    }
    wl_display_flush(s->wl_dpy);
    return true;
}

void sb_sh_wayland_cancel_read(LinuxShell *s) {
    if (s->wl_dpy) wl_display_cancel_read(s->wl_dpy);
}

void sb_sh_display_finish_poll(LinuxShell *s, bool wl_prepared, int poll_r, short revents) {
    if (wl_prepared) {
        if (poll_r > 0 && (revents & (POLLERR | POLLHUP | POLLNVAL))) {
            wl_display_cancel_read(s->wl_dpy);
            s->closed = true;
            sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_QUIT, .t_ns = sb_sh_mono_ns() });
        } else if (poll_r > 0 && (revents & POLLIN)) {
            if (wl_display_read_events(s->wl_dpy) < 0 || wl_display_dispatch_pending(s->wl_dpy) < 0) {
                s->closed = true;
                sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_QUIT, .t_ns = sb_sh_mono_ns() });
            }
        } else {
            wl_display_cancel_read(s->wl_dpy);
        }
    }
    if (poll_r > 0 && s->kind == GUI2_LINUX_SURFACE_XCB) {
        if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
            s->closed = true;
            sb_sh_push_ev(s, (HostEvent){ .kind = GUI2_EV_QUIT, .t_ns = sb_sh_mono_ns() });
        } else if (revents & POLLIN) {
            pump_xcb_events(s);
        }
    }
}
