// Linux audio (pactl), color picker, OCR (tesseract), and ctl socket.
#define _GNU_SOURCE
#include "os_linux_internal.h"
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>

// ============================================================================
// PipeWire / PulseAudio Audio Device Switcher & Volume (pactl)
// ============================================================================
typedef struct {
    uint64_t id;
    bool     is_input;
    char     pactl_name[256];
} AudioDevMap;
static AudioDevMap g_audio_devs[64];
static uint32_t    g_audio_dev_count = 0;


// One line of `pactl <arg1> <arg2>`, forced to LC_ALL=C: pactl translates its own yes/no values,
// so a localized session would otherwise read "ja"/"nein" as neither. False on any failure or empty output.
static bool read_pactl_one_line_argv(const char *arg1, const char *arg2, char *out, size_t out_sz) {
    out[0] = 0;
    char *argv[4] = { (char *)"pactl", (char *)arg1, (char *)arg2, NULL };
    Gui2LinuxChildOpts opts = { .timeout_ms = 200, .merge_stderr = false, .drain_to_eof = false, .force_c_locale = true };
    int code = 127;
    size_t n = gui2_linux_run_child(argv, &opts, out, out_sz, &code);
    if (code != 0 || n == 0) {
        out[0] = 0;
        return false;
    }
    char *nl = strchr(out, '\n');
    if (nl) *nl = 0;
    os_lin_trim_nl(out);
    return out[0] != 0;
}

static size_t emit_pactl_dev(
    bool is_input, uint64_t cur_id, const char *cur_name, const char *cur_desc,
    const char *def_name, uint8_t *buf, size_t off, size_t cap
) {
    if (!cur_name[0] || (is_input && strstr(cur_name, ".monitor") != NULL)) return off;
    int is_def = (def_name[0] && strcmp(cur_name, def_name) == 0) ? 1 : 0;
    const char *tr = strstr(cur_name, "bluez") ? "bluetooth" : (strstr(cur_name, "usb") ? "usb" : "builtin");
    const char *disp = cur_desc[0] ? cur_desc : cur_name;
    if (g_audio_dev_count < 64) {
        g_audio_devs[g_audio_dev_count].id = cur_id;
        g_audio_devs[g_audio_dev_count].is_input = is_input;
        snprintf(g_audio_devs[g_audio_dev_count].pactl_name, sizeof(g_audio_devs[0].pactl_name), "%s", cur_name);
        g_audio_dev_count++;
    }
    int w = snprintf((char *)buf + off, cap - off, "DEV\t%llu\t%s\t%d\t%s\t%s\n",
                     (unsigned long long)cur_id, is_input ? "in" : "out", is_def, tr, disp);
    if (w > 0 && off + (size_t)w < cap) off += (size_t)w;
    return off;
}

static size_t append_pactl_devs(bool is_input, const char *def_name, uint8_t *buf, size_t off, size_t cap) {
    char *raw = (char *)malloc(65536u);
    if (!raw) return off;
    char *argv[4] = { (char *)"pactl", (char *)"list", (char *)(is_input ? "sources" : "sinks"), NULL };
    Gui2LinuxChildOpts opts = { .timeout_ms = 200, .merge_stderr = false, .drain_to_eof = false, .force_c_locale = true };
    int code = 127;
    size_t n = gui2_linux_run_child(argv, &opts, raw, 65536u, &code);
    if (n == 0 || code == 124) {
        free(raw);
        return off;
    }
    uint64_t cur_id = 0;
    char cur_name[256] = { 0 };
    char cur_desc[256] = { 0 };
    bool have = false;
    char *cursor = raw;
    while (*cursor) {
        char *line = cursor;
        char *nl = strchr(cursor, '\n');
        if (nl) { *nl = '\0'; cursor = nl + 1; }
        else { cursor += strlen(cursor); }
        os_lin_trim_nl(line);
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(line, is_input ? "Source #" : "Sink #", is_input ? 8 : 6) == 0) {
            if (have) off = emit_pactl_dev(is_input, cur_id, cur_name, cur_desc, def_name, buf, off, cap);
            cur_id = gui2_parse_u64(line + (is_input ? 8 : 6), NULL);
            cur_name[0] = 0; cur_desc[0] = 0; have = true;
        } else if (strncmp(p, "Name: ", 6) == 0) {
            snprintf(cur_name, sizeof(cur_name), "%s", p + 6);
        } else if (strncmp(p, "Description: ", 13) == 0) {
            snprintf(cur_desc, sizeof(cur_desc), "%s", p + 13);
        }
    }
    if (have) off = emit_pactl_dev(is_input, cur_id, cur_name, cur_desc, def_name, buf, off, cap);
    free(raw);
    return off;
}

uint64_t switchblade_mac_audio_read(uint8_t *buf, uint64_t cap) {
    if (!buf || cap == 0 || !os_lin_has_cmd("pactl")) return 0;
    g_audio_dev_count = 0;
    char def_sink[256] = { 0 }, def_src[256] = { 0 }, vol_s[256] = { 0 }, mute_s[128] = { 0 };
    // Bail immediately if PipeWire/PulseAudio is unresponsive instead of stalling across 6 calls.
    if (!read_pactl_one_line_argv("get-default-sink", NULL, def_sink, sizeof(def_sink))) return 0;
    if (!read_pactl_one_line_argv("get-default-source", NULL, def_src, sizeof(def_src))) return 0;
    (void)read_pactl_one_line_argv("get-sink-volume", "@DEFAULT_SINK@", vol_s, sizeof(vol_s));
    (void)read_pactl_one_line_argv("get-sink-mute", "@DEFAULT_SINK@", mute_s, sizeof(mute_s));
    uint64_t pct = 50;
    char *pc = strchr(vol_s, '%');
    if (pc) {
        char *q = pc;
        while (q > vol_s && q[-1] >= '0' && q[-1] <= '9') q--;
        pct = gui2_parse_u64(q, NULL);
        if (pct > 100) pct = 100;
    }
    int muted = strstr(mute_s, "yes") ? 1 : 0;
    size_t off = 0;
    int w = snprintf((char *)buf, (size_t)cap, "VOL\t%llu\t%d\t1\n", (unsigned long long)pct, muted);
    if (w > 0 && (size_t)w < cap) off = (size_t)w;
    off = append_pactl_devs(false, def_sink, buf, off, (size_t)cap);
    off = append_pactl_devs(true, def_src, buf, off, (size_t)cap);
    return (uint64_t)off;
}

static uint64_t spawn_detached_pactl(const char *subcmd, const char *arg1, const char *arg2) {
    char *argv[5] = { (char *)"pactl", (char *)subcmd, (char *)arg1, (char *)arg2, NULL };
    return gui2_linux_spawn_detached(argv) ? 1u : 0u;
}

uint64_t switchblade_mac_audio_set_default(uint64_t id, uint64_t inp) {
    if (!os_lin_has_cmd("pactl")) return 0;
    const char *name = NULL;
    for (uint32_t i = 0; i < g_audio_dev_count; i++) {
        if (g_audio_devs[i].id == id && g_audio_devs[i].is_input == (inp != 0)) {
            name = g_audio_devs[i].pactl_name;
            break;
        }
    }
    if (!name) return 0;
    return spawn_detached_pactl(inp ? "set-default-source" : "set-default-sink", name, NULL);
}

uint64_t switchblade_mac_audio_set_volume(uint64_t pct) {
    if (!os_lin_has_cmd("pactl")) return 0;
    if (pct > 100) pct = 100;
    char arg[32]; snprintf(arg, sizeof(arg), "%llu%%", (unsigned long long)pct);
    return spawn_detached_pactl("set-sink-volume", "@DEFAULT_SINK@", arg);
}

uint64_t switchblade_mac_audio_set_mute(uint64_t m) {
    if (!os_lin_has_cmd("pactl")) return 0;
    return spawn_detached_pactl("set-sink-mute", "@DEFAULT_SINK@", m ? "1" : "0");
}

// System commands: only the default-input mute toggle has a portable Linux equivalent (pactl).
// Keep Awake, Finder hidden files, disk eject, and notification dismissal stay macOS-only (0).
uint64_t switchblade_mac_system_command(uint64_t op) {
    if (op != SWITCHBLADE_SYS_OP_MIC_MUTE_TOGGLE) return 0;
    if (!os_lin_has_cmd("pactl")) return 0;
    char *argv[5] = { (char *)"pactl", (char *)"set-source-mute", (char *)"@DEFAULT_SOURCE@", (char *)"toggle", NULL };
    Gui2LinuxChildOpts opts = { .timeout_ms = 200, .merge_stderr = false, .drain_to_eof = false, .force_c_locale = true };
    char out[64] = { 0 };
    int code = 127;
    (void)gui2_linux_run_child(argv, &opts, out, sizeof(out), &code);
    if (code != 0) return 0;
    char mute_s[128] = { 0 };
    if (!read_pactl_one_line_argv("get-source-mute", "@DEFAULT_SOURCE@", mute_s, sizeof(mute_s))) return 0;
    if (strstr(mute_s, "yes")) return 2uLL;
    if (strstr(mute_s, "no")) return 1uLL;
    return 0;
}

// ============================================================================
// Color Picker (hyprpicker / kdialog / zenity) & Screen OCR (grim + slurp + tesseract)
// ============================================================================
static void *color_pick_thread(void *arg) {
    uint64_t host = (uint64_t)(uintptr_t)arg;
    char *argv_hp[] = { (char *)"hyprpicker", (char *)"-n", NULL };
    char *argv_kd[] = { (char *)"kdialog", (char *)"--getcolor", NULL };
    char *argv_zn[] = { (char *)"zenity", (char *)"--color-selection", NULL };
    char *const *argv = NULL;
    if (os_lin_has_cmd("hyprpicker")) argv = argv_hp;
    else if (os_lin_has_cmd("kdialog")) argv = argv_kd;
    else if (os_lin_has_cmd("zenity")) argv = argv_zn;
    if (!argv) { gui2_linux_shell_post_menu(host, GUI2_MENU_COLOR_CANCELLED, 0); return NULL; }

    char out[128] = { 0 };
    Gui2LinuxChildOpts opts = { .timeout_ms = 120000, .merge_stderr = false, .drain_to_eof = true };
    int code = 127;
    if (gui2_linux_run_child((char *const *)argv, &opts, out, sizeof(out), &code) > 0 && code == 0) {
        os_lin_trim_nl(out);
    }
    char *h = strchr(out, '#');
    if (h && strlen(h) >= 7) {
        int r1 = os_lin_hex_val(h[1]), r2 = os_lin_hex_val(h[2]);
        int g1 = os_lin_hex_val(h[3]), g2 = os_lin_hex_val(h[4]);
        int b1 = os_lin_hex_val(h[5]), b2 = os_lin_hex_val(h[6]);
        if (r1 >= 0 && r2 >= 0 && g1 >= 0 && g2 >= 0 && b1 >= 0 && b2 >= 0) {
            int32_t packed = ((r1 * 16 + r2) << 16) | ((g1 * 16 + g2) << 8) | (b1 * 16 + b2);
            gui2_linux_shell_post_menu(host, GUI2_MENU_COLOR_PICKED, packed);
            return NULL;
        }
    }
    gui2_linux_shell_post_menu(host, GUI2_MENU_COLOR_CANCELLED, 0);
    return NULL;
}

uint64_t switchblade_mac_pick_color(uint64_t h) {
    pthread_t th;
    if (pthread_create(&th, NULL, color_pick_thread, (void *)(uintptr_t)h) != 0) return 0;
    pthread_detach(th);
    return 1;
}

static pthread_mutex_t g_socr_mu = PTHREAD_MUTEX_INITIALIZER;
static char            g_socr_buf[32768];
static size_t          g_socr_len = 0;

static void *screen_ocr_thread(void *arg) {
    uint64_t host = (uint64_t)(uintptr_t)arg;
    if (!os_lin_has_cmd("tesseract") || !os_lin_has_cmd("grim") || !os_lin_has_cmd("slurp")) {
        pthread_mutex_lock(&g_socr_mu);
        snprintf(g_socr_buf, sizeof(g_socr_buf), "CANCEL\n");
        g_socr_len = strlen(g_socr_buf);
        pthread_mutex_unlock(&g_socr_mu);
        gui2_linux_shell_post_menu(host, GUI2_MENU_SCREEN_OCR_READY, 0);
        return NULL;
    }

    char geom[128] = { 0 };
    char *slurp_argv[] = { (char *)"slurp", NULL };
    Gui2LinuxChildOpts slurp_opts = { .timeout_ms = 60000, .merge_stderr = false, .drain_to_eof = true };
    int slurp_code = 127;
    (void)gui2_linux_run_child(slurp_argv, &slurp_opts, geom, sizeof(geom), &slurp_code);
    os_lin_trim_nl(geom);
    if (slurp_code != 0 || !geom[0]) {
        pthread_mutex_lock(&g_socr_mu);
        snprintf(g_socr_buf, sizeof(g_socr_buf), "CANCEL\n");
        g_socr_len = strlen(g_socr_buf);
        pthread_mutex_unlock(&g_socr_mu);
        gui2_linux_shell_post_menu(host, GUI2_MENU_SCREEN_OCR_READY, 0);
        return NULL;
    }

    char raw[30000] = { 0 };
    size_t n = 0;
    char tmp_dir[256] = "/tmp/" BRAND_CLI "-socr-XXXXXX";
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0] == '/' && access(rt, W_OK | X_OK) == 0) {
        int tw = snprintf(tmp_dir, sizeof(tmp_dir), "%s/" BRAND_CLI "-socr-XXXXXX", rt);
        if (tw <= 0 || (size_t)tw >= sizeof(tmp_dir)) snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/" BRAND_CLI "-socr-XXXXXX");
    }
    if (mkdtemp(tmp_dir) != NULL) {
        (void)chmod(tmp_dir, 0700);
        char png_path[320];
        snprintf(png_path, sizeof(png_path), "%s/crop.png", tmp_dir);
        char *grim_argv[] = { (char *)"grim", (char *)"-g", geom, png_path, NULL };
        Gui2LinuxChildOpts grim_opts = { .timeout_ms = 5000, .merge_stderr = false, .drain_to_eof = true };
        char sink_out[64];
        int grim_code = 127;
        (void)gui2_linux_run_child(grim_argv, &grim_opts, sink_out, sizeof(sink_out), &grim_code);
        if (grim_code == 0) {
            char *tess_argv[] = { (char *)"tesseract", png_path, (char *)"stdout", NULL };
            Gui2LinuxChildOpts tess_opts = { .timeout_ms = 10000, .merge_stderr = false, .drain_to_eof = true };
            int tess_code = 127;
            n = gui2_linux_run_child(tess_argv, &tess_opts, raw, sizeof(raw), &tess_code);
            if (tess_code != 0) { n = 0; raw[0] = 0; }
        }
        unlink(png_path);
        rmdir(tmp_dir);
    }

    while (n > 0 && (raw[n - 1] == '\n' || raw[n - 1] == '\r' || raw[n - 1] == ' ')) raw[--n] = 0;
    pthread_mutex_lock(&g_socr_mu);
    if (n == 0) {
        snprintf(g_socr_buf, sizeof(g_socr_buf), "EMPTY\n");
    } else {
        snprintf(g_socr_buf, sizeof(g_socr_buf), "OK\t%s", raw);
    }
    g_socr_len = strlen(g_socr_buf);
    pthread_mutex_unlock(&g_socr_mu);
    gui2_linux_shell_post_menu(host, GUI2_MENU_SCREEN_OCR_READY, 0);
    return NULL;
}

uint64_t switchblade_mac_screen_ocr(uint64_t host) {
    pthread_t th;
    if (pthread_create(&th, NULL, screen_ocr_thread, (void *)(uintptr_t)host) != 0) return 0;
    pthread_detach(th);
    return 1;
}

uint64_t switchblade_mac_screen_ocr_read(uint64_t host, uint8_t *b, uint64_t c) {
    (void)host;
    if (!b || c == 0) return 0;
    pthread_mutex_lock(&g_socr_mu);
    size_t n = gui2_linux_utf8_floor((const uint8_t *)g_socr_buf, g_socr_len, (size_t)c);
    if (n > 0) memcpy(b, g_socr_buf, n);
    g_socr_len = 0;
    pthread_mutex_unlock(&g_socr_mu);
    return (uint64_t)n;
}

// ============================================================================
// Local POSIX Unix Control Socket (ctl_start / take / reply / stop / call)
// ============================================================================
static pthread_mutex_t g_ctl_mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int     g_ctl_listen = -1;
static char            g_ctl_path[512];
static _Atomic bool    g_ctl_stop_flag = false;
static uint64_t        g_ctl_host = 0;
static int             g_ctl_req_fds[16] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
static uint64_t        g_ctl_req_ids[16];
static char           *g_ctl_req_body[16];
static int             g_ctl_q_head = 0, g_ctl_q_tail = 0;
static uint64_t        g_ctl_next_id = 1;

#define LINUX_CTL_MAX_REQ (64u * 1024u)

static bool linux_ctl_write_all(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t w = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        off += (size_t)w;
    }
    return true;
}

static size_t linux_ctl_read_line(int fd, char *buf, size_t cap) {
    size_t len = 0;
    while (len + 1 < cap) {
        char ch = 0;
        ssize_t r = recv(fd, &ch, 1, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0 || ch == '\n') break;
        if (ch != '\r') buf[len++] = ch;
    }
    buf[len] = '\0';
    return len;
}

static bool linux_ctl_peer_uid_ok(int fd) {
    struct ucred cred;
    socklen_t len = (socklen_t)sizeof(cred);
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 &&
           len == (socklen_t)sizeof(cred) &&
           cred.uid == geteuid();
}

uint64_t switchblade_mac_ctl_stop(uint64_t h);

static void *ctl_accept_thread(void *arg) {
    (void)arg;
    while (!atomic_load(&g_ctl_stop_flag)) {
        int lfd = atomic_load(&g_ctl_listen);
        if (lfd < 0) break;
        int cfd = accept(lfd, NULL, NULL);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (!linux_ctl_peer_uid_ok(cfd)) {
            close(cfd);
            continue;
        }
        struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
        (void)setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        (void)setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        char *buf = (char *)malloc(LINUX_CTL_MAX_REQ);
        if (!buf) { close(cfd); continue; }
        size_t n = linux_ctl_read_line(cfd, buf, LINUX_CTL_MAX_REQ);
        if (n == 0) { free(buf); close(cfd); continue; }
        pthread_mutex_lock(&g_ctl_mu);
        int next = (g_ctl_q_tail + 1) % 16;
        if (!atomic_load(&g_ctl_stop_flag) && next != g_ctl_q_head) {
            uint64_t id = g_ctl_next_id++;
            if (g_ctl_req_fds[g_ctl_q_tail] >= 0) {
                close(g_ctl_req_fds[g_ctl_q_tail]);
                g_ctl_req_fds[g_ctl_q_tail] = -1;
            }
            if (g_ctl_req_body[g_ctl_q_tail]) {
                free(g_ctl_req_body[g_ctl_q_tail]);
                g_ctl_req_body[g_ctl_q_tail] = NULL;
            }
            g_ctl_req_fds[g_ctl_q_tail] = cfd;
            g_ctl_req_ids[g_ctl_q_tail] = id;
            g_ctl_req_body[g_ctl_q_tail] = buf;
            g_ctl_q_tail = next;
            uint64_t host = g_ctl_host;
            pthread_mutex_unlock(&g_ctl_mu);
            gui2_linux_shell_post_menu(host, GUI2_MENU_CONTROL_REQ, 0);
        } else {
            pthread_mutex_unlock(&g_ctl_mu);
            free(buf);
            close(cfd);
        }
    }
    return NULL;
}

uint64_t switchblade_mac_ctl_start(uint64_t h, const uint8_t *p, uint64_t pl) {
    if (!p || pl == 0 || pl >= sizeof(g_ctl_path)) return 0;
    if (atomic_load(&g_ctl_listen) >= 0) (void)switchblade_mac_ctl_stop(h);
    char path[sizeof(g_ctl_path)];
    os_lin_cstr_from_slice(path, sizeof(path), p, pl);
    (void)os_lin_mkdir_parent_0700(path);
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != geteuid() || unlink(path) != 0) return 0;
    } else if (errno != ENOENT) {
        return 0;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    (void)fchmod(fd, 0600);
    struct sockaddr_un addr; memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) { close(fd); return 0; }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) { close(fd); return 0; }
    (void)chmod(path, 0600);
    if (listen(fd, 8) != 0) { close(fd); unlink(path); return 0; }
    pthread_mutex_lock(&g_ctl_mu);
    snprintf(g_ctl_path, sizeof(g_ctl_path), "%s", path);
    for (int i = 0; i < 16; i++) {
        if (g_ctl_req_fds[i] >= 0) { close(g_ctl_req_fds[i]); g_ctl_req_fds[i] = -1; }
        if (g_ctl_req_body[i]) { free(g_ctl_req_body[i]); g_ctl_req_body[i] = NULL; }
        g_ctl_req_ids[i] = 0;
    }
    g_ctl_q_head = 0;
    g_ctl_q_tail = 0;
    g_ctl_host = h;
    atomic_store(&g_ctl_stop_flag, false);
    atomic_store(&g_ctl_listen, fd);
    pthread_mutex_unlock(&g_ctl_mu);
    pthread_t th;
    if (pthread_create(&th, NULL, ctl_accept_thread, NULL) != 0) {
        (void)switchblade_mac_ctl_stop(h);
        return 0;
    }
    pthread_detach(th);
    return 1;
}

uint64_t switchblade_mac_ctl_take(uint64_t h, uint8_t *b, uint64_t c) {
    (void)h;
    if (!b || c == 0) return 0;
    pthread_mutex_lock(&g_ctl_mu);
    if (g_ctl_q_head == g_ctl_q_tail) { pthread_mutex_unlock(&g_ctl_mu); return 0; }
    int slot = g_ctl_q_head;
    uint64_t id = g_ctl_req_ids[slot];
    char *body = g_ctl_req_body[slot];
    g_ctl_req_body[slot] = NULL;
    g_ctl_q_head = (slot + 1) % 16;
    int w = snprintf((char *)b, (size_t)c, "%llu\t%s", (unsigned long long)id, body ? body : "");
    bool ok = (w > 0 && (uint64_t)w < c);
    int orphan_fd = -1;
    if (!ok) {
        orphan_fd = g_ctl_req_fds[slot];
        g_ctl_req_fds[slot] = -1;
        g_ctl_req_ids[slot] = 0;
    }
    pthread_mutex_unlock(&g_ctl_mu);
    if (orphan_fd >= 0) close(orphan_fd);
    free(body);
    return ok ? (uint64_t)w : 0;
}

uint64_t switchblade_mac_ctl_reply(uint64_t h, uint64_t id, const uint8_t *r, uint64_t rl) {
    (void)h;
    pthread_mutex_lock(&g_ctl_mu);
    int fd = -1;
    for (int i = 0; i < 16; i++) {
        if (g_ctl_req_ids[i] == id && g_ctl_req_fds[i] >= 0) {
            fd = g_ctl_req_fds[i];
            g_ctl_req_fds[i] = -1;
            break;
        }
    }
    pthread_mutex_unlock(&g_ctl_mu);
    if (fd < 0) return 0;
    if (r && rl > 0) (void)linux_ctl_write_all(fd, (const char *)r, (size_t)rl);
    (void)linux_ctl_write_all(fd, "\n", 1);
    close(fd);
    return 1;
}

uint64_t switchblade_mac_ctl_stop(uint64_t h) {
    (void)h;
    atomic_store(&g_ctl_stop_flag, true);
    int lfd = atomic_exchange(&g_ctl_listen, -1);
    if (lfd >= 0) {
        (void)shutdown(lfd, SHUT_RDWR);
        close(lfd);
    }
    pthread_mutex_lock(&g_ctl_mu);
    if (g_ctl_path[0]) {
        unlink(g_ctl_path);
        g_ctl_path[0] = '\0';
    }
    for (int i = 0; i < 16; i++) {
        if (g_ctl_req_fds[i] >= 0) { close(g_ctl_req_fds[i]); g_ctl_req_fds[i] = -1; }
        if (g_ctl_req_body[i]) { free(g_ctl_req_body[i]); g_ctl_req_body[i] = NULL; }
        g_ctl_req_ids[i] = 0;
    }
    g_ctl_q_head = 0;
    g_ctl_q_tail = 0;
    pthread_mutex_unlock(&g_ctl_mu);
    return 1;
}

uint64_t switchblade_mac_ctl_call(const uint8_t *p, uint64_t pl, const uint8_t *r, uint64_t rl, uint8_t *o, uint64_t oc) {
    if (!p || pl == 0 || !r || !o || oc == 0) return 0;
    char path[512]; os_lin_cstr_from_slice(path, sizeof(path), p, pl);
    struct sockaddr_un addr; memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) return 0;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;
    struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) { close(fd); return 0; }
    if (!linux_ctl_write_all(fd, (const char *)r, (size_t)rl) || !linux_ctl_write_all(fd, "\n", 1)) {
        close(fd);
        return 0;
    }
    size_t total = linux_ctl_read_line(fd, (char *)o, (size_t)oc);
    close(fd);
    return (uint64_t)total;
}

// ============================================================================
// Linux Clipboard Image OCR (tesseract via gui2_linux_run_child, 256-record FIFO)
// ============================================================================
#define LINUX_OCR_CAP 256
static char        *g_ocr_items[LINUX_OCR_CAP];
static OsLinStrRing g_ocr_ring = {
    .mu = PTHREAD_MUTEX_INITIALIZER, .items = g_ocr_items, .cap = LINUX_OCR_CAP,
};

static void linux_ocr_push(const char *path, const char *text) {
    size_t pl = strlen(path), tl = strlen(text);
    char *rec = (char *)malloc(pl + tl + 2);
    if (!rec) return;
    for (size_t i = 0; i < pl; i++) {
        char c = path[i];
        rec[i] = (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    }
    rec[pl] = '\t';
    memcpy(rec + pl + 1, text, tl + 1);
    os_lin_ring_push(&g_ocr_ring, rec, true);
}

typedef struct { uint64_t host; char path[1024]; } LinuxOcrJob;

static void *linux_ocr_thread(void *arg) {
    LinuxOcrJob *j = (LinuxOcrJob *)arg;
    char text[4096] = {0};
    if (os_lin_has_cmd("tesseract") && access(j->path, R_OK) == 0) {
        char *argv[] = { (char *)"tesseract", j->path, (char *)"stdout", (char *)"--psm", (char *)"6", NULL };
        Gui2LinuxChildOpts opts = { .timeout_ms = 10000, .merge_stderr = false, .drain_to_eof = true };
        int code = 127;
        if (gui2_linux_run_child(argv, &opts, text, sizeof(text), &code) > 0 && code == 0) {
            os_lin_trim_clean(text);
        } else {
            text[0] = 0;
        }
    }
    linux_ocr_push(j->path, text);
    gui2_linux_shell_post_menu(j->host, GUI2_MENU_CLIP_OCR_READY, 0);
    free(j);
    return NULL;
}

uint64_t switchblade_mac_ocr_image(uint64_t host, const uint8_t *p, uint64_t pl) {
    if (!host || !p || pl == 0 || pl >= 1024) return 0;
    LinuxOcrJob *j = (LinuxOcrJob *)calloc(1, sizeof(LinuxOcrJob));
    if (!j) return 0;
    j->host = host;
    os_lin_cstr_from_slice(j->path, sizeof(j->path), p, pl);
    pthread_t th;
    if (pthread_create(&th, NULL, linux_ocr_thread, j) != 0) { free(j); return 0; }
    pthread_detach(th);
    return 1;
}

uint64_t switchblade_mac_ocr_worker(const uint8_t *p, uint64_t pl, uint64_t nl) {
    (void)p; (void)pl; (void)nl;
    return 1;
}

uint64_t switchblade_mac_ocr_drain(uint64_t host, uint8_t *b, uint64_t c) {
    (void)host;
    return os_lin_ring_drain(&g_ocr_ring, b, c, false);
}
