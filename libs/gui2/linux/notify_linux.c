#define _POSIX_C_SOURCE 200809L
// Switchblade's Linux notification seam: one detached `notify-send` per finished timer, no shell, and no
// sound. Titles and bodies are copied into fixed buffers with control bytes folded to spaces, so a
// label can never inject an argument or a line break into the desktop notification.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "gui2_linux.h"
#include "brand.h"

#define NOTIFY_TITLE_CAP 128u
#define NOTIFY_BODY_CAP  544u

/// Copy `len` bytes of `src` into `dst` as one NUL-terminated argument: control bytes and line breaks
/// become spaces, and a cut lands on a UTF-8 code-point boundary.
static void notify_sanitize(const uint8_t *src, uint64_t len, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src || len == 0) return;
    size_t n = gui2_linux_utf8_floor(src, (size_t)len, cap - 1u);
    for (size_t i = 0; i < n; i++) {
        uint8_t c = src[i];
        dst[i] = (c < 0x20u || c == 0x7Fu) ? ' ' : (char)c;
    }
    dst[n] = '\0';
}

/// 1 when Switchblade could ask for notification permission: every Linux desktop notification is a plain
/// notify-send call, so there is no system grant to request and only headless declines.
uint64_t switchblade_mac_notify_ask(uint64_t host) {
    return gui2_linux_shell_is_headless(host) ? 0u : 1u;
}

/// Post one silent desktop notification for a finished timer; 0 when headless or the text is unusable.
uint64_t switchblade_mac_notify(uint64_t host, const uint8_t *title, uint64_t title_len, const uint8_t *body, uint64_t body_len) {
    if (gui2_linux_shell_is_headless(host) || !title || title_len == 0u || title_len > 96u || body_len > 512u) return 0u;
    char title_buf[NOTIFY_TITLE_CAP];
    char body_buf[NOTIFY_BODY_CAP];
    notify_sanitize(title, title_len, title_buf, sizeof(title_buf));
    notify_sanitize(body, body_len, body_buf, sizeof(body_buf));
    if (title_buf[0] == '\0') return 0u;
    char *argv[8];
    argv[0] = (char *)"notify-send";
    argv[1] = (char *)"--app-name=" BRAND_NAME;
    argv[2] = (char *)"-h";
    argv[3] = (char *)"string:sound-name:complete";
    argv[4] = (char *)"--";
    argv[5] = title_buf;
    argv[6] = body_buf;
    argv[7] = NULL;
    return gui2_linux_spawn_detached(argv) ? 1u : 0u;
}
