// Unit tests for the Linux zwp_text_input_v3 protocol descriptors, atomic IME state
// machine, UTF-8/oversized guards, and LinuxShell inbox/FIFO 1:1 pairing (no display required):
//   clang -std=c11 -O2 -Wall -Wextra -Werror \
//     -Ilibs/gui2/linux -Ilibs/ui/mac -Ilibs/switchblade_host/mac \
//     tests/ime_linux_test.c \
//     $(pkg-config --cflags --libs wayland-client xcb) -lpthread -lm \
//     -o .build/ime_linux_test && .build/ime_linux_test
#define _GNU_SOURCE
#include "shell_linux_internal.h"
#define SB_SH_IME_WAYLAND_PROTO
#define SB_SH_IME_WAYLAND_SHELL
#include "shell_linux_ime.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check_msg(const struct wl_message *m, const char *name, const char *sig) {
    assert(strcmp(m->name, name) == 0);
    assert(strcmp(m->signature, sig) == 0);
    assert(m->types != NULL);
}

static bool valid_utf8(const uint8_t *p, size_t n) {
    return ui_utf8_clamp(p, n, n) == n;
}

static void test_protocol_descriptors(void) {
    assert(strcmp(sb_zwp_text_input_manager_v3_interface.name, "zwp_text_input_manager_v3") == 0);
    assert(sb_zwp_text_input_manager_v3_interface.version == 1);
    assert(sb_zwp_text_input_manager_v3_interface.method_count == 2);
    assert(sb_zwp_text_input_manager_v3_interface.event_count == 0);
    check_msg(&sb_zwp_text_input_manager_v3_interface.methods[SB_ZWP_TI_MGR_V3_DESTROY], "destroy", "");
    check_msg(&sb_zwp_text_input_manager_v3_interface.methods[SB_ZWP_TI_MGR_V3_GET_TEXT_INPUT],
              "get_text_input", "no");
    assert(sb_zwp_text_input_manager_v3_interface.methods[1].types[0] == &sb_zwp_text_input_v3_interface);
    assert(sb_zwp_text_input_manager_v3_interface.methods[1].types[1] == &wl_seat_interface);

    assert(strcmp(sb_zwp_text_input_v3_interface.name, "zwp_text_input_v3") == 0);
    assert(sb_zwp_text_input_v3_interface.version == 1);
    assert(sb_zwp_text_input_v3_interface.method_count == 8);
    assert(sb_zwp_text_input_v3_interface.event_count == 6);
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_DESTROY], "destroy", "");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_ENABLE], "enable", "");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_DISABLE], "disable", "");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_SET_SURROUNDING_TEXT], "set_surrounding_text", "sii");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_SET_TEXT_CHANGE_CAUSE], "set_text_change_cause", "u");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_SET_CONTENT_TYPE], "set_content_type", "uu");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_SET_CURSOR_RECTANGLE], "set_cursor_rectangle", "iiii");
    check_msg(&sb_zwp_text_input_v3_interface.methods[SB_ZWP_TI_V3_COMMIT], "commit", "");

    check_msg(&sb_zwp_text_input_v3_interface.events[0], "enter", "o");
    assert(sb_zwp_text_input_v3_interface.events[0].types[0] == &wl_surface_interface);
    check_msg(&sb_zwp_text_input_v3_interface.events[1], "leave", "o");
    assert(sb_zwp_text_input_v3_interface.events[1].types[0] == &wl_surface_interface);
    check_msg(&sb_zwp_text_input_v3_interface.events[2], "preedit_string", "?sii");
    check_msg(&sb_zwp_text_input_v3_interface.events[3], "commit_string", "?s");
    check_msg(&sb_zwp_text_input_v3_interface.events[4], "delete_surrounding_text", "uu");
    check_msg(&sb_zwp_text_input_v3_interface.events[5], "done", "u");

    assert(SB_ZWP_TI_V3_CONTENT_HINT_NONE == 0u);
    assert(SB_ZWP_TI_V3_CONTENT_PURPOSE_NORMAL == 0u);
}

static void test_enter_leave_and_cursor_sync(void) {
    SbImeState st = { 0 };

    // Before enter, sync is a no-op and does not bump commit_serial.
    SbImeSyncAction act = sb_ime_plan_sync(&st, 1.0f);
    assert(!act.send_commit && !act.send_enable && !act.send_disable && !act.send_rect);
    assert(st.commit_serial == 0u);

    // Enter enables by default at the search input rect (19, 16, 2, 24).
    sb_ime_on_enter(&st);
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(act.send_enable && act.send_rect && act.send_commit && !act.send_disable);
    assert(act.rect.x == 19 && act.rect.y == 16 && act.rect.w == 2 && act.rect.h == 24);
    assert(st.enabled && st.commit_serial == 1u);

    // Re-syncing without movement is a no-op.
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(!act.send_commit && st.commit_serial == 1u);

    // UI scale change updates surface-local cursor rectangle.
    act = sb_ime_plan_sync(&st, 1.5f);
    assert(!act.send_enable && act.send_rect && act.send_commit);
    assert(act.rect.x == 29 && act.rect.y == 24 && act.rect.w == 3 && act.rect.h == 36);
    assert(st.commit_serial == 2u);

    // Explicit active cursor moves rect and deduplicates sub-pixel repeats.
    sb_ime_set_cursor(&st, (UiImeCursor){ .x = 100.0f, .y = 20.0f, .w = 1.5f, .h = 24.0f, .active = 1u });
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(!act.send_enable && act.send_rect && act.send_commit);
    assert(act.rect.x == 100 && act.rect.y == 20 && act.rect.w == 2 && act.rect.h == 24);
    assert(st.commit_serial == 3u);

    sb_ime_set_cursor(&st, (UiImeCursor){ .x = 100.1f, .y = 20.0f, .w = 1.6f, .h = 24.0f, .active = 1u });
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(!act.send_commit && st.commit_serial == 3u);

    // Non-finite and extreme coordinates clamp safely.
    sb_ime_set_cursor(&st, (UiImeCursor){ .x = NAN, .y = INFINITY, .w = -5.0f, .h = 1e9f, .active = 1u });
    SbImeRect cr = sb_ime_compute_rect(&st, NAN);
    assert(cr.x == 19 && cr.y == 16 && cr.w == 1 && cr.h == SB_IME_COORD_MAX);

    // Explicit inactive cursor disables and clears active/pending preedit.
    sb_ime_stage_preedit(&st, "ni", 2, 2);
    SbImeDoneOut out;
    sb_ime_apply_done(&st, st.commit_serial, &out);
    assert(st.preedit_len == 2u);
    sb_ime_stage_commit(&st, "x");
    sb_ime_set_cursor(&st, (UiImeCursor){ .active = 0u });
    assert(st.preedit_len == 0u && st.pend_commit_len == 0u);
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(act.send_disable && act.send_commit && !act.send_enable && !st.enabled);
    assert(st.commit_serial == 4u);

    // Leave while disabled does not send a second disable; keeps cursor_explicit when reset_explicit=false.
    bool had = true, send_dis = true;
    sb_ime_on_leave(&st, false, &had, &send_dis);
    assert(!had && !send_dis && st.cursor_explicit && st.commit_serial == 4u);

    // Re-enter while explicitly inactive stays disabled.
    sb_ime_on_enter(&st);
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(!act.send_commit && !st.enabled && st.commit_serial == 4u);

    // Hide (reset_explicit=true) restores default-enabled behavior on next enter.
    sb_ime_on_leave(&st, true, &had, &send_dis);
    assert(!st.cursor_explicit);
    sb_ime_on_enter(&st);
    act = sb_ime_plan_sync(&st, 1.0f);
    assert(act.send_enable && act.send_commit && st.commit_serial == 5u);

    // Leave while enabled with active preedit requests disable and increments serial.
    sb_ime_stage_preedit(&st, "あ", 3, 3);
    sb_ime_apply_done(&st, 5u, &out);
    sb_ime_on_leave(&st, false, &had, &send_dis);
    assert(had && send_dis && !st.entered && !st.enabled && st.preedit_len == 0u);
    assert(st.commit_serial == 6u);

    // Destroy resets commit_serial for a future zwp_text_input_v3 instance.
    sb_ime_on_destroy(&st);
    assert(st.commit_serial == 0u && st.last_done_serial == 0u);
}

static void test_atomic_done_and_serial(void) {
    SbImeState st = { 0 };
    SbImeDoneOut out;

    // Events before enter are discarded on done.
    sb_ime_stage_commit(&st, "你好");
    sb_ime_apply_done(&st, 0u, &out);
    assert(!out.applied && !out.has_commit && st.pend_commit_len == 0u);

    sb_ime_on_enter(&st);
    (void)sb_ime_plan_sync(&st, 1.0f);
    assert(st.commit_serial == 1u);

    // Staging does not mutate active preedit before done; later events overwrite earlier ones.
    sb_ime_stage_preedit(&st, "n", 1, 1);
    sb_ime_stage_preedit(&st, "nihao", 5, 5);
    sb_ime_stage_commit(&st, "discard");
    sb_ime_stage_commit(&st, NULL);
    assert(st.preedit_len == 0u);

    sb_ime_apply_done(&st, 1u, &out);
    assert(out.applied && out.serial_matched);
    assert(!out.clear_preedit && !out.has_commit && out.emit_preedit);
    assert(out.preedit_len == 5u && out.preedit_sel_start == 5u && out.preedit_sel_end == 5u);
    assert(strcmp(st.preedit, "nihao") == 0);

    // Identical preedit on next done deduplicates cleanly.
    sb_ime_stage_preedit(&st, "nihao", 5, 5);
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.applied && !out.clear_preedit && !out.emit_preedit && !out.has_commit);

    // Partial commit + remaining preedit + delete_surrounding in one atomic done.
    sb_ime_stage_delete_surrounding(&st, 1u, 2u);
    sb_ime_stage_delete_surrounding(&st, UINT32_MAX, 3u);
    sb_ime_stage_commit(&st, "你");
    sb_ime_stage_preedit(&st, "hao", 3, 3);
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.applied && out.serial_matched);
    assert(out.clear_preedit);
    assert(out.del_before == SB_IME_DEL_MAX && out.del_after == 3u);
    assert(out.has_commit && out.commit_composed && out.commit_len == 3u);
    assert(out.commit_first_scalar == 0x4F60u);
    assert(strcmp(out.commit_buf, "你") == 0);
    assert(out.emit_preedit && out.preedit_len == 3u && strcmp(st.preedit, "hao") == 0);
    assert(st.pend_del_before == 0u && st.pend_del_after == 0u);

    // Commit with NO preedit_string in the cycle clears existing preedit (double-buffered reset).
    sb_ime_stage_commit(&st, "好");
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.applied && out.clear_preedit && out.has_commit && out.commit_composed);
    assert(out.commit_first_scalar == 0x597Du && !out.emit_preedit && st.preedit_len == 0u);
    assert(out.del_before == 0u && out.del_after == 0u);

    // Empty done with no active preedit emits nothing.
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.applied && !out.clear_preedit && !out.has_commit && !out.emit_preedit);

    // Direct commit with no prior preedit sets commit_composed = false.
    // Mismatched serial still applies text per text-input-unstable-v3, with serial_matched = false.
    sb_ime_stage_commit(&st, "한글");
    sb_ime_apply_done(&st, 99u, &out);
    assert(out.applied && !out.serial_matched && st.last_done_serial == 99u);
    assert(out.has_commit && !out.commit_composed && out.commit_len == 6u);
    assert(out.commit_first_scalar == 0xD55Cu);
    assert(st.commit_serial == 1u);

    // preedit_string(NULL, -1, -1) clears active preedit.
    sb_ime_stage_preedit(&st, "にほん", 3, 6);
    sb_ime_apply_done(&st, 1u, &out);
    assert(st.preedit_len == 9u);
    sb_ime_stage_preedit(&st, NULL, -1, -1);
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.clear_preedit && !out.emit_preedit && st.preedit_len == 0u);

    // Pending state is dropped on leave before done.
    sb_ime_stage_preedit(&st, "ghost", 5, 5);
    sb_ime_stage_commit(&st, "ghost");
    bool had = false, dis = false;
    sb_ime_on_leave(&st, false, &had, &dis);
    assert(!had && dis && st.pend_preedit_len == 0u && st.pend_commit_len == 0u);
    sb_ime_apply_done(&st, st.commit_serial, &out);
    assert(!out.applied);
}

static void test_utf8_cursor_and_oversized_guards(void) {
    SbImeState st = { 0 };
    SbImeDoneOut out;
    sb_ime_on_enter(&st);
    (void)sb_ime_plan_sync(&st, 1.0f);

    // Invalid UTF-8 at byte 0: 0xFF, overlong, UTF-16 surrogate, > U+10FFFF, truncated.
    const char *bad[] = {
        "\xFF\xFE",
        "\xC0\xAF",
        "\xED\xA0\x80",
        "\xF4\x90\x80\x80",
        "\xE3\x81",
        ("\x80" "abc"),
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        sb_ime_stage_commit(&st, bad[i]);
        sb_ime_stage_preedit(&st, bad[i], 0, 2);
        sb_ime_apply_done(&st, 1u, &out);
        assert(out.applied && !out.has_commit && !out.emit_preedit && st.preedit_len == 0u);
    }

    // Interior invalid UTF-8 clamps to the valid RFC-3629 prefix.
    sb_ime_stage_commit(&st, "ok\xFF" "bad");
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.has_commit && out.commit_len == 2u && strcmp(out.commit_buf, "ok") == 0);

    // Preedit cursor: hidden (-1, -1), mid-scalar, reversed, and out-of-bounds.
    sb_ime_stage_preedit(&st, "にほん", -1, -1);
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.preedit_sel_start == 0u && out.preedit_sel_end == 0u);

    sb_ime_stage_preedit(&st, "にほん", 1, 5); // mid 'に' (0..3) and mid 'ほ' (3..6)
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.preedit_sel_start == 0u && out.preedit_sel_end == 3u);

    sb_ime_stage_preedit(&st, "にほん", 6, 3); // reversed
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.preedit_sel_start == 3u && out.preedit_sel_end == 6u);

    sb_ime_stage_preedit(&st, "にほん", 9999, 9999); // past end
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.preedit_sel_start == 9u && out.preedit_sel_end == 9u);

    // Small-buffer read clamps on a UTF-8 boundary and NUL-terminates when space remains.
    uint8_t small[5];
    memset(small, 0xAA, sizeof(small));
    size_t rn = sb_ime_read_preedit(&st, small, sizeof(small));
    assert(rn == 3u && memcmp(small, "に", 3) == 0 && small[3] == 0u);
    assert(sb_ime_read_preedit(&st, NULL, 16) == 0u);
    assert(sb_ime_read_preedit(&st, small, 0) == 0u);

    // Oversized multi-byte string: 'x' + 400 * "あ" (1201 bytes) -> 1021 bytes (1 + 340*3 <= 1023).
    char big[1 + 400 * 3 + 1];
    big[0] = 'x';
    for (size_t i = 0; i < 400; i++) {
        big[1 + i * 3 + 0] = (char)0xE3;
        big[1 + i * 3 + 1] = (char)0x81;
        big[1 + i * 3 + 2] = (char)0x82;
    }
    big[sizeof(big) - 1] = '\0';

    sb_ime_stage_preedit(&st, big, 0, (int32_t)sizeof(big));
    sb_ime_stage_commit(&st, big);
    sb_ime_apply_done(&st, 1u, &out);
    assert(out.has_commit && out.commit_len == 1021u);
    assert(valid_utf8((const uint8_t *)out.commit_buf, out.commit_len));
    assert(out.commit_buf[1021] == '\0');
    assert(out.emit_preedit && out.preedit_len == 1021u && out.preedit_sel_end == 1021u);
    assert(valid_utf8((const uint8_t *)st.preedit, st.preedit_len));
    assert(st.preedit[1021] == '\0');
}

static bool pop_ev(LinuxShell *s, HostEvent *ev) {
    if (s->head == s->tail) return false;
    *ev = s->inbox[s->head];
    s->head = (s->head + 1u) % INBOX_CAP;
    return true;
}

static void test_shell_callbacks_and_fifo_pairing(void) {
    LinuxShell *s = (LinuxShell *)calloc(1, sizeof(LinuxShell));
    assert(s != NULL);
    pthread_mutex_init(&s->inbox_mu, NULL);
    s->kind = GUI2_LINUX_SURFACE_WAYLAND;
    s->ui_scale = 1.0f;
    struct wl_surface *my_surf = (struct wl_surface *)(uintptr_t)0x1000u;
    struct wl_surface *other_surf = (struct wl_surface *)(uintptr_t)0x2000u;
    s->wl_surf = my_surf;

    // Enter on another surface is ignored.
    sb_sh_wl_ti_l.enter(s, NULL, other_surf);
    assert(!s->ime.entered);

    // Enter on our surface enables (wl_ti is NULL so no wire call is made).
    sb_sh_wl_ti_l.enter(s, NULL, my_surf);
    assert(s->ime.entered && s->ime.enabled && s->ime.commit_serial == 1u);

    // Preedit -> done -> commit -> done produces paired HostEvents and FIFO entry.
    sb_sh_wl_ti_l.preedit_string(s, NULL, "に", 3, 3);
    assert(s->head == s->tail);
    sb_sh_wl_ti_l.done(s, NULL, 1u);

    HostEvent ev;
    assert(pop_ev(s, &ev) && ev.kind == UI_EV_PREEDIT && ev.mods == 3u && ev.a == 3 && ev.b == 3);
    assert(!pop_ev(s, &ev));

    sb_sh_wl_ti_l.commit_string(s, NULL, "日本");
    sb_sh_wl_ti_l.done(s, NULL, 1u);
    assert(pop_ev(s, &ev) && ev.kind == UI_EV_PREEDIT && ev.mods == 0u);
    assert(pop_ev(s, &ev) && ev.kind == UI_EV_COMMIT && ev.mods == UI_COMMIT_COMPOSED &&
           ev.a == 6 && ev.b == 0x65E5);
    assert(!pop_ev(s, &ev));

    uint8_t buf[64];
    assert(sb_ime_pop_commit(&s->ime, buf, sizeof(buf)) == 6u);
    assert(memcmp(buf, "日本", 6) == 0 && buf[6] == 0u);
    assert(s->ime.commits.count == 0u);

    // Stale serial does not flush cursor_dirty; matching serial does.
    sb_ime_set_cursor(&s->ime, (UiImeCursor){ .x = 80.0f, .y = 16.0f, .w = 2.0f, .h = 24.0f, .active = 1u });
    assert(s->ime.cursor_dirty);
    sb_sh_wl_ti_l.done(s, NULL, 0u);
    assert(s->ime.cursor_dirty && s->ime.commit_serial == 1u);
    sb_sh_wl_ti_l.done(s, NULL, 1u);
    assert(!s->ime.cursor_dirty && s->ime.commit_serial == 2u);

    // Saturated inbox rolls back UiImeCommitQueue so FIFO and inbox never desync.
    for (uint32_t i = 0; i < INBOX_CAP - 1u; i++) {
        assert(sb_sh_inbox_push_locked(s, (HostEvent){ .kind = GUI2_EV_KEY, .a = 'a' }));
    }
    assert(!sb_sh_inbox_push_locked(s, (HostEvent){ .kind = GUI2_EV_KEY, .a = 'b' }));
    sb_sh_wl_ti_l.commit_string(s, NULL, "drop");
    sb_sh_wl_ti_l.done(s, NULL, 2u);
    assert(s->ime.commits.count == 0u);
    s->head = s->tail = 0u;

    // Saturated UiImeCommitQueue never emits an orphaned UI_EV_COMMIT.
    for (uint32_t i = 0; i < UI_IME_COMMIT_MAX + 3u; i++) {
        sb_sh_wl_ti_l.commit_string(s, NULL, "a");
        sb_sh_wl_ti_l.done(s, NULL, 2u);
    }
    uint32_t commit_evs = 0u;
    while (pop_ev(s, &ev)) {
        if (ev.kind == UI_EV_COMMIT) commit_evs++;
    }
    assert(commit_evs == UI_IME_COMMIT_MAX && s->ime.commits.count == UI_IME_COMMIT_MAX);

    // Leave on another surface is ignored; leave with NULL surface clears active preedit.
    sb_sh_wl_ti_l.preedit_string(s, NULL, "か", 3, 3);
    sb_sh_wl_ti_l.done(s, NULL, 2u);
    assert(pop_ev(s, &ev) && ev.kind == UI_EV_PREEDIT && ev.mods == 3u);
    sb_sh_wl_ti_l.leave(s, NULL, other_surf);
    assert(s->ime.entered && s->ime.preedit_len == 3u);
    sb_sh_wl_ti_l.leave(s, NULL, NULL);
    assert(!s->ime.entered && s->ime.preedit_len == 0u);
    assert(pop_ev(s, &ev) && ev.kind == UI_EV_PREEDIT && ev.mods == 0u);

    pthread_mutex_destroy(&s->inbox_mu);
    free(s);
}

int main(void) {
    test_protocol_descriptors();
    test_enter_leave_and_cursor_sync();
    test_atomic_done_and_serial();
    test_utf8_cursor_and_oversized_guards();
    test_shell_callbacks_and_fifo_pairing();
    printf("ime_linux_test: ok\n");
    return 0;
}
