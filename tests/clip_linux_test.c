// Which clipboard tool Linux uses, without a display or a real clipboard:
//   clang -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -Ilibs/gui2/linux -Ilibs/ui/mac \
//     -Ilibs/switchblade_host/mac tests/clip_linux_test.c -Wl,--gc-sections -lpthread \
//     -o .build/clip_linux_test && .build/clip_linux_test
//
// wl-paste and wl-copy may run only where the compositor has a data-control protocol. On GNOME they
// take the keyboard, and the panel hides on focus loss.
#include "../libs/gui2/linux/os_linux_clip.c"
#include <assert.h>

static bool g_data_control;
static char g_tools[64];
static char g_ran[64];

bool gui2_linux_shell_has_data_control(void) { return g_data_control; }
bool gui2_linux_has_cmd(const char *cmd) {
    char needle[32];
    snprintf(needle, sizeof(needle), " %s ", cmd);
    return strstr(g_tools, needle) != NULL;
}
size_t gui2_linux_run_child(char *const argv[], const Gui2LinuxChildOpts *opts, char *buf, size_t cap, int *code) {
    (void)opts;
    snprintf(g_ran, sizeof(g_ran), "%s", argv[0]);
    *code = 0;
    return (size_t)snprintf(buf, cap, "UTF8_STRING");
}
bool gui2_linux_shell_is_headless(uint64_t host) { (void)host; return false; }
void gui2_linux_shell_post_menu(uint64_t host, int32_t a, int32_t b) { (void)host; (void)a; (void)b; }
bool gui2_linux_write_private_bytes(const char *path, const uint8_t *data, size_t len) { (void)path; (void)data; (void)len; return false; }

static void session(bool data_control, const char *tools) {
    g_data_control = data_control;
    snprintf(g_tools, sizeof(g_tools), " %s ", tools);
    g_ran[0] = '\0';
    g_clip_snap.until_ns = 0;
}

static const char *polled(void) {
    uint8_t buf[64];
    (void)switchblade_mac_read_clipboard(1u, buf, sizeof(buf));
    return g_ran;
}

int main(void) {
    setenv("WAYLAND_DISPLAY", "wayland-0", 1);
    setenv("DISPLAY", ":0", 1);

    // GNOME, as the .deb installs it.
    session(false, "wl-paste wl-copy xclip");
    assert(strcmp(polled(), "xclip") == 0);
    assert(pick_clip_write_backend() == CLIP_BACKEND_XCLIP);

    // GNOME without xclip: no history, rather than a panel that closes. A copy still works.
    session(false, "wl-paste wl-copy");
    assert(polled()[0] == '\0');
    assert(pick_clip_write_backend() == CLIP_BACKEND_WL);

    // Sway, Hyprland and KDE keep wl-clipboard.
    session(true, "wl-paste wl-copy xclip");
    assert(strcmp(polled(), "wl-paste") == 0);
    assert(pick_clip_write_backend() == CLIP_BACKEND_WL);

    // X11.
    unsetenv("WAYLAND_DISPLAY");
    session(false, "wl-paste wl-copy xclip");
    assert(strcmp(polled(), "xclip") == 0);
    assert(pick_clip_write_backend() == CLIP_BACKEND_XCLIP);

    puts("clip_linux_test: ok");
    return 0;
}
