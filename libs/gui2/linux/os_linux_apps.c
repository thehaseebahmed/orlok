// Linux .desktop application catalog scanner, launcher, doctor diagnostics, and /proc lifecycle.
#define _GNU_SOURCE
#include "os_linux_internal.h"

// ============================================================================
// URL / App launching & .desktop scanning + /proc processes
// ============================================================================
// Undo the Freedesktop Desktop Entry general string-value escapes (\s, \n, \t, \r, \\).
// Unknown \x sequences are kept verbatim so non-conforming single-escaped Exec lines still parse.
size_t os_lin_unescape_desktop_string(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0u) return 0u;
    if (!src) { dst[0] = '\0'; return 0u; }
    size_t o = 0u;
    for (size_t i = 0u; src[i] && o + 1u < dst_sz; ) {
        if (src[i] == '\\' && src[i + 1u]) {
            char n = src[i + 1u];
            char rep = 0;
            if (n == 's') rep = ' ';
            else if (n == 'n') rep = '\n';
            else if (n == 't') rep = '\t';
            else if (n == 'r') rep = '\r';
            else if (n == '\\') rep = '\\';
            if (rep != 0) {
                dst[o++] = rep;
                i += 2u;
                continue;
            }
        }
        dst[o++] = src[i++];
    }
    dst[o] = '\0';
    return o;
}

static bool is_desktop_drop_field_code(char c) {
    return c == 'f' || c == 'F' || c == 'u' || c == 'U' ||
           c == 'd' || c == 'D' || c == 'n' || c == 'N' ||
           c == 'v' || c == 'm';
}

static void exec_pool_append(char *pool, size_t pool_sz, size_t *p, const char *s) {
    for (size_t k = 0u; s[k] && *p + 1u < pool_sz; k++) pool[(*p)++] = s[k];
}

// Parse a raw Freedesktop Desktop Entry Exec= value directly into argv[] (no Bourne shell).
// Applies the spec's general string-value unescaping first, then Exec quoting and field codes.
size_t os_lin_parse_desktop_exec_argv_ex(
    const char *exec_line, const char *name, const char *icon, const char *desktop_path,
    char *pool, size_t pool_sz, char **argv, size_t max_args
) {
    if (!argv || max_args == 0u) return 0u;
    argv[0] = NULL;
    if (!exec_line || !pool || pool_sz == 0u) return 0u;

    char stack_buf[2048];
    char *heap_buf = NULL;
    size_t raw_len = strlen(exec_line);
    char *line = stack_buf;
    size_t line_sz = sizeof(stack_buf);
    if (raw_len + 1u > sizeof(stack_buf)) {
        heap_buf = (char *)malloc(raw_len + 1u);
        if (!heap_buf) return 0u;
        line = heap_buf;
        line_sz = raw_len + 1u;
    }
    (void)os_lin_unescape_desktop_string(exec_line, line, line_sz);

    size_t argc = 0u;
    size_t p = 0u;
    size_t i = 0u;
    while (line[i] && argc + 1u < max_args) {
        while (line[i] == ' ' || line[i] == '\t') i++;
        if (!line[i]) break;
        size_t tok_start = p;
        char quote = 0;
        bool drop_tok = false;
        bool has_literal = false;
        bool emit_icon = false;
        while (line[i]) {
            char c = line[i];
            if (quote) {
                if (quote == '"' && c == '\\' && line[i + 1u]) {
                    char next = line[i + 1u];
                    if (next == '"' || next == '`' || next == '$' || next == '\\') {
                        if (p + 1u < pool_sz) pool[p++] = next;
                        has_literal = true;
                        i += 2u;
                        continue;
                    }
                }
                if (c == quote) { quote = 0; i++; continue; }
            } else {
                if (c == ' ' || c == '\t') break;
                if (c == '"' || c == '\'') { quote = c; i++; continue; }
                if (c == '\\' && line[i + 1u]) {
                    if (p + 1u < pool_sz) pool[p++] = line[i + 1u];
                    has_literal = true;
                    i += 2u;
                    continue;
                }
            }
            if (c == '%' && line[i + 1u]) {
                char fc = line[i + 1u];
                if (fc == '%') {
                    if (p + 1u < pool_sz) pool[p++] = '%';
                    has_literal = true;
                    i += 2u;
                    continue;
                }
                if (fc == 'i') {
                    char after = line[i + 2u];
                    if (icon && icon[0] && !quote && !has_literal &&
                        (after == '\0' || after == ' ' || after == '\t')) {
                        emit_icon = true;
                    } else {
                        drop_tok = true;
                    }
                    i += 2u;
                    continue;
                }
                if (fc == 'c') {
                    if (name && name[0]) { exec_pool_append(pool, pool_sz, &p, name); has_literal = true; }
                    else drop_tok = true;
                    i += 2u;
                    continue;
                }
                if (fc == 'k') {
                    if (desktop_path && desktop_path[0]) { exec_pool_append(pool, pool_sz, &p, desktop_path); has_literal = true; }
                    else drop_tok = true;
                    i += 2u;
                    continue;
                }
                if (is_desktop_drop_field_code(fc)) {
                    drop_tok = true;
                    i += 2u;
                    continue;
                }
            }
            if (p + 1u < pool_sz) pool[p++] = c;
            has_literal = true;
            i++;
        }
        if (emit_icon) {
            p = tok_start;
            size_t ilen = strlen(icon);
            if (argc + 2u < max_args && p + 7u + ilen + 1u <= pool_sz) {
                memcpy(pool + p, "--icon", 7u);
                argv[argc++] = pool + p;
                p += 7u;
                memcpy(pool + p, icon, ilen + 1u);
                argv[argc++] = pool + p;
                p += ilen + 1u;
            }
            continue;
        }
        if (drop_tok) {
            p = tok_start;
            continue;
        }
        if (p >= pool_sz) break;
        pool[p++] = '\0';
        argv[argc++] = pool + tok_start;
    }
    argv[argc] = NULL;
    free(heap_buf);
    return argc;
}

size_t os_lin_parse_desktop_exec_argv(const char *exec_line, char *pool, size_t pool_sz, char **argv, size_t max_args) {
    return os_lin_parse_desktop_exec_argv_ex(exec_line, NULL, NULL, NULL, pool, pool_sz, argv, max_args);
}

static bool linux_desktop_argv_ok(char *const *argv, size_t argc) {
    if (!argv || argc == 0 || !argv[0] || !argv[0][0]) return false;
    if (!os_lin_has_cmd(argv[0])) return false;
    if (strcmp(argv[0], "env") == 0 || strcmp(argv[0], "/usr/bin/env") == 0) {
        size_t i = 1u;
        while (i < argc && argv[i]) {
            if (strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--ignore-environment") == 0) {
                i++;
            } else if (strcmp(argv[i], "-u") == 0 && i + 1u < argc) {
                i += 2u;
            } else if (argv[i][0] != '=' && strchr(argv[i], '=') != NULL) {
                i++;
            } else {
                break;
            }
        }
        if (i >= argc || !argv[i] || !os_lin_has_cmd(argv[i])) return false;
    }
    return true;
}

static bool linux_is_executable_shebang(const char *p, const struct stat *st) {
    if (!p || !st || !S_ISREG(st->st_mode)) return false;
    if ((st->st_mode & 0111) == 0 || access(p, X_OK) != 0) return false;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    unsigned char hdr[2] = { 0, 0 };
    ssize_t n;
    do {
        n = read(fd, hdr, 2);
    } while (n < 0 && errno == EINTR);
    close(fd);
    return n == 2 && hdr[0] == '#' && hdr[1] == '!';
}

// Detached launcher for xdg-open / gio launch that watches up to `watch_ms` (350 ms) for immediate
// non-zero exit (e.g. exit 3/4 missing MIME handler) while keeping surviving handlers detached with zero zombies.
static bool linux_spawn_detached_watched(char *const argv[], const char *work_dir, int watch_ms) {
    if (!argv || !argv[0] || !argv[0][0]) return false;
    int status_pipe[2];
    if (pipe2(status_pipe, O_CLOEXEC) != 0) return false;

    pid_t mid = fork();
    if (mid < 0) {
        close(status_pipe[0]);
        close(status_pipe[1]);
        return false;
    }
    if (mid == 0) {
        close(status_pipe[0]);
        pid_t watcher = fork();
        if (watcher < 0) {
            uint8_t ok = 0;
            os_lin_write_all_fd(status_pipe[1], &ok, 1);
            close(status_pipe[1]);
            _exit(1);
        }
        if (watcher > 0) {
            close(status_pipe[1]);
            _exit(0);
        }
        int sfd = os_lin_move_fd_above_stdio_cloexec(status_pipe[1]);
        os_lin_detach_stdio();

        int exec_pipe[2];
        if (pipe2(exec_pipe, O_CLOEXEC) != 0) {
            uint8_t ok = 0;
            os_lin_write_all_fd(sfd, &ok, 1);
            close(sfd);
            _exit(1);
        }
        pid_t worker = fork();
        if (worker < 0) {
            close(exec_pipe[0]);
            close(exec_pipe[1]);
            uint8_t ok = 0;
            os_lin_write_all_fd(sfd, &ok, 1);
            close(sfd);
            _exit(1);
        }
        if (worker == 0) {
            close(sfd);
            close(exec_pipe[0]);
            int efd = os_lin_move_fd_above_stdio_cloexec(exec_pipe[1]);
            if (work_dir && work_dir[0] && chdir(work_dir) != 0) {
                int err = errno ? errno : ENOENT;
                os_lin_write_all_fd(efd, &err, sizeof(err));
                close(efd);
                _exit(126);
            }
            execvp(argv[0], argv);
            int err = errno ? errno : ENOENT;
            os_lin_write_all_fd(efd, &err, sizeof(err));
            close(efd);
            _exit(127);
        }

        close(exec_pipe[1]);
        int exec_err = 0;
        ssize_t enr;
        do {
            enr = read(exec_pipe[0], &exec_err, sizeof(exec_err));
        } while (enr < 0 && errno == EINTR);
        close(exec_pipe[0]);
        if (enr != 0 || exec_err != 0) {
            int wst = 0;
            (void)os_lin_waitpid_nointr(worker, &wst, 0);
            uint8_t ok = 0;
            os_lin_write_all_fd(sfd, &ok, 1);
            close(sfd);
            _exit(0);
        }

        uint64_t deadline_ns = os_lin_mono_ns() + (uint64_t)(watch_ms > 0 ? watch_ms : 0) * 1000000uLL;
        uint8_t ok = 1u;
        for (;;) {
            int wst = 0;
            pid_t wp = os_lin_waitpid_nointr(worker, &wst, WNOHANG);
            if (wp == worker) {
                ok = (WIFEXITED(wst) && WEXITSTATUS(wst) == 0) ? 1u : 0u;
                break;
            }
            if (wp < 0) {
                ok = 0u;
                break;
            }
            uint64_t now = os_lin_mono_ns();
            if (now >= deadline_ns) {
                ok = 1u;
                break;
            }
            uint64_t rem_ns = deadline_ns - now;
            uint64_t step_ns = rem_ns < 5000000uLL ? rem_ns : 5000000uLL;
            struct timespec req = {
                .tv_sec = (time_t)(step_ns / 1000000000uLL),
                .tv_nsec = (long)(step_ns % 1000000000uLL),
            };
            (void)nanosleep(&req, NULL);
        }
        os_lin_write_all_fd(sfd, &ok, 1);
        close(sfd);
        _exit(0);
    }

    close(status_pipe[1]);
    int mid_st = -1;
    pid_t wr = os_lin_waitpid_nointr(mid, &mid_st, 0);
    uint8_t ok = 0;
    struct pollfd pfd = { .fd = status_pipe[0], .events = POLLIN };
    int poll_timeout = (watch_ms > 0 ? watch_ms : 0) + 150;
    int pr;
    do {
        pr = poll(&pfd, 1, poll_timeout);
    } while (pr < 0 && errno == EINTR);
    if (pr > 0) {
        ssize_t nr;
        do {
            nr = read(status_pipe[0], &ok, 1);
        } while (nr < 0 && errno == EINTR);
        if (nr != 1) ok = 0;
    }
    close(status_pipe[0]);
    if (wr != mid || !WIFEXITED(mid_st) || WEXITSTATUS(mid_st) != 0) return false;
    return ok == 1u;
}

// Match macOS and Windows: reject empty, NUL-containing, truncated-UTF-8, or >=4096-byte URLs
// instead of silently shortening them before passing to xdg-open / gio.
#define OS_LIN_OPEN_URL_MAX_BYTES 4096u

uint64_t switchblade_mac_open_url(const uint8_t *url, uint64_t url_len) {
    if (!url || url_len == 0 || url_len >= OS_LIN_OPEN_URL_MAX_BYTES) return 0u;
    if (memchr(url, '\0', (size_t)url_len) != NULL) return 0u;
    if (gui2_linux_utf8_floor(url, (size_t)url_len, (size_t)url_len) != (size_t)url_len) return 0u;
    char u[OS_LIN_OPEN_URL_MAX_BYTES];
    memcpy(u, url, (size_t)url_len);
    u[url_len] = '\0';
    if (os_lin_debug_on()) fprintf(stderr, "[" BRAND_CLI "] open_url: %s\n", u);
    if (os_lin_has_cmd("xdg-open")) {
        char *argv[] = { (char *)"xdg-open", u, NULL };
        return gui2_linux_spawn_detached(argv) ? 1u : 0u;
    }
    if (os_lin_has_cmd("gio")) {
        char *argv[] = { (char *)"gio", (char *)"open", u, NULL };
        return gui2_linux_spawn_detached(argv) ? 1u : 0u;
    }
    return 0u;
}

uint64_t switchblade_mac_open_app_url(const uint8_t *path, uint64_t path_len) {
    char p[1024]; os_lin_cstr_from_slice(p, sizeof(p), path, path_len);
    if (!p[0]) return 0u;
    char exec_line[1024] = { 0 };
    char try_exec[512] = { 0 };
    char work_dir[1024] = { 0 };
    char app_name[256] = { 0 };
    char app_icon[256] = { 0 };
    bool in_terminal = false;
    size_t plen = strlen(p);
    if (plen > 8 && strcmp(p + plen - 8, ".desktop") == 0) {
        FILE *f = fopen(p, "r");
        if (!f) return 0u;
        char line[1024];
        bool in_entry = false;
        while (fgets(line, sizeof(line), f)) {
            size_t ll = strlen(line);
            while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = 0;
            if (line[0] == '[') { in_entry = (strcmp(line, "[Desktop Entry]") == 0); continue; }
            if (!in_entry) continue;
            if (strncmp(line, "Exec=", 5) == 0 && !exec_line[0]) {
                snprintf(exec_line, sizeof(exec_line), "%s", line + 5);
            } else if (strncmp(line, "TryExec=", 8) == 0 && !try_exec[0]) {
                snprintf(try_exec, sizeof(try_exec), "%s", line + 8);
            } else if (strncmp(line, "Path=", 5) == 0 && !work_dir[0]) {
                snprintf(work_dir, sizeof(work_dir), "%s", line + 5);
            } else if (strncmp(line, "Name=", 5) == 0 && !app_name[0]) {
                (void)os_lin_unescape_desktop_string(line + 5, app_name, sizeof(app_name));
            } else if (strncmp(line, "Icon=", 5) == 0 && !app_icon[0]) {
                (void)os_lin_unescape_desktop_string(line + 5, app_icon, sizeof(app_icon));
            } else if (strcmp(line, "Terminal=true") == 0) {
                in_terminal = true;
            }
        }
        fclose(f);
        if (os_lin_debug_on()) {
            fprintf(stderr, "[" BRAND_CLI "] open_app: path=%s terminal=%d exec=%s\n", p, in_terminal ? 1 : 0, exec_line);
        }
        if (try_exec[0] && !os_lin_has_cmd(try_exec)) return 0u;
        if (work_dir[0]) {
            struct stat wd_st;
            if (stat(work_dir, &wd_st) != 0 || !S_ISDIR(wd_st.st_mode)) return 0u;
        }
        if (exec_line[0]) {
            char pool[1024];
            char *argv[64];
            size_t argc = os_lin_parse_desktop_exec_argv_ex(exec_line, app_name, app_icon, p, pool, sizeof(pool), argv, 64u);
            if (!linux_desktop_argv_ok(argv, argc)) return 0u;
            if (in_terminal && !os_lin_has_terminal()) return 0u;
            return os_lin_spawn_detached_exec(NULL, argv, work_dir, in_terminal, argc) ? 1u : 0u;
        }
        if (!os_lin_has_cmd("gio")) return 0u;
        char *gio_argv[] = { (char *)"gio", (char *)"launch", p, NULL };
        return linux_spawn_detached_watched(gio_argv, work_dir, 350) ? 1u : 0u;
    }

    if (os_lin_debug_on()) {
        fprintf(stderr, "[" BRAND_CLI "] open_app: path=%s\n", p);
    }
    if (strstr(p, "://") == NULL) {
        struct stat st;
        if (stat(p, &st) != 0) return 0u;
        if (linux_is_executable_shebang(p, &st)) {
            char *argv[] = { p, NULL };
            return os_lin_spawn_detached_exec(p, argv, NULL, false, 1u) ? 1u : 0u;
        }
    }
    if (!os_lin_has_cmd("xdg-open")) return 0u;
    char *xdg_argv[] = { (char *)"xdg-open", p, NULL };
    return linux_spawn_detached_watched(xdg_argv, NULL, 350) ? 1u : 0u;
}

static void linux_apps_add_dir(Gui2LinuxAppDir *dirs, int *nd, int max_d,
                               const char *dir, int prio, bool existing_only) {
    if (!dir || dir[0] != '/' || *nd >= max_d) return;
    if (strlen(dir) >= sizeof(dirs[0].dir)) return;
    if (existing_only) {
        struct stat st;
        if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    }
    for (int i = 0; i < *nd; i++) {
        if (strcmp(dirs[i].dir, dir) == 0) return;
    }
    snprintf(dirs[*nd].dir, sizeof(dirs[*nd].dir), "%s", dir);
    dirs[*nd].prio = prio;
    (*nd)++;
}

static void linux_apps_add_joined(Gui2LinuxAppDir *dirs, int *nd, int max_d,
                                  const char *base, size_t base_len, const char *suffix,
                                  int prio, bool existing_only) {
    if (!base || base_len == 0 || base[0] != '/') return;
    while (base_len > 1u && base[base_len - 1u] == '/') base_len--;
    char tmp[1024];
    int w = (base_len == 1u)
        ? snprintf(tmp, sizeof(tmp), "/%s", suffix)
        : snprintf(tmp, sizeof(tmp), "%.*s/%s", (int)base_len, base, suffix);
    if (w <= 0 || (size_t)w >= sizeof(tmp)) return;
    linux_apps_add_dir(dirs, nd, max_d, tmp, prio, existing_only);
}

int gui2_linux_collect_app_dirs(const char *home_override, bool existing_only,
                                Gui2LinuxAppDir *dirs, int max_dirs) {
    if (!dirs || max_dirs <= 0) return 0;
    int nd = 0;
    const char *home = (home_override && home_override[0]) ? home_override : getenv("HOME");
    const char *xdg_home = getenv("XDG_DATA_HOME");
    if (xdg_home && xdg_home[0] == '/') {
        linux_apps_add_joined(dirs, &nd, max_dirs, xdg_home, strlen(xdg_home), "applications", 3, existing_only);
    } else if (home && home[0] == '/') {
        linux_apps_add_joined(dirs, &nd, max_dirs, home, strlen(home), ".local/share/applications", 3, existing_only);
    }
    const char *xdg_dirs = getenv("XDG_DATA_DIRS");
    if (!xdg_dirs || !xdg_dirs[0]) xdg_dirs = "/usr/local/share:/usr/share";
    const char *xp = xdg_dirs;
    while (*xp) {
        const char *col = strchr(xp, ':');
        size_t l = col ? (size_t)(col - xp) : strlen(xp);
        if (l > 0 && xp[0] == '/') {
            linux_apps_add_joined(dirs, &nd, max_dirs, xp, l, "applications", 2, existing_only);
        }
        if (!col) break;
        xp = col + 1;
    }
    if (xdg_home && xdg_home[0] == '/') {
        linux_apps_add_joined(dirs, &nd, max_dirs, xdg_home, strlen(xdg_home),
                              "flatpak/exports/share/applications", 2, existing_only);
    } else if (home && home[0] == '/') {
        linux_apps_add_joined(dirs, &nd, max_dirs, home, strlen(home),
                              ".local/share/flatpak/exports/share/applications", 2, existing_only);
    }
    linux_apps_add_dir(dirs, &nd, max_dirs, "/var/lib/flatpak/exports/share/applications", 2, existing_only);
    linux_apps_add_dir(dirs, &nd, max_dirs, "/usr/local/share/applications", 2, existing_only);
    linux_apps_add_dir(dirs, &nd, max_dirs, "/usr/share/applications", 1, existing_only);
    linux_apps_add_dir(dirs, &nd, max_dirs, "/var/lib/snapd/desktop/applications", 1, existing_only);
    return nd;
}

// One TSV field: tabs/CR/LF become spaces (the wire format is line oriented), and Keywords=';'
// separators become spaces so the catalog can split on whitespace.
static void linux_tsv_field(char *dst, size_t cap, const char *src, bool keywords) {
    if (!dst || cap == 0) return;
    size_t o = 0;
    if (!src) src = "";
    for (size_t i = 0; src[i] && o + 1u < cap; i++) {
        char ch = src[i];
        if (keywords && ch == ';') ch = ' ';
        if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
        dst[o++] = ch;
    }
    dst[o] = 0;
}

static size_t linux_apps_append(
    uint8_t *buf, size_t cap, size_t off,
    const char *full, const char *canon, const char *parent, const char *desktop_id,
    const char *name, const char *generic, const char *keywords, int prio,
    bool has_icon, bool is_running, long long mtime_s
) {
    if (off >= cap) return off;
    char f_name[512], f_generic[512], f_kws[1024];
    linux_tsv_field(f_name, sizeof(f_name), name, false);
    linux_tsv_field(f_generic, sizeof(f_generic), generic, false);
    linux_tsv_field(f_kws, sizeof(f_kws), keywords, true);
    int w = snprintf(
        (char *)buf + off, cap - off, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%lld\n",
        full, canon, parent, desktop_id, f_name, f_generic, f_kws, prio,
        has_icon ? 1 : 0, is_running ? 1 : 0, mtime_s
    );
    if (w > 0 && (size_t)w < cap - off) return off + (size_t)w;
    return off;
}

// True when ';'-separated OnlyShowIn/NotShowIn matches any ':'-separated XDG_CURRENT_DESKTOP entry.
static bool desktop_list_matches(const char *list, const char *cur) {
    if (!list || !list[0] || !cur || !cur[0]) return false;
    for (const char *p = list; *p; ) {
        size_t pl = strcspn(p, ";");
        for (const char *c = cur; pl > 0 && *c; ) {
            size_t cl = strcspn(c, ":");
            if (cl == pl && memcmp(p, c, pl) == 0) return true;
            c += cl + (c[cl] == ':' ? 1u : 0u);
        }
        p += pl + (p[pl] == ';' ? 1u : 0u);
    }
    return false;
}

typedef struct {
    dev_t dev;
    ino_t ino;
} DesktopDirIno;

static bool walk_desktop_rec(
    const char *dir, const char *prefix, int depth,
    DesktopDirIno *anc, int *dirs_left,
    OsLinDesktopVisitFn fn, void *ctx
) {
    DIR *d = opendir(dir);
    if (!d) return true;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char full[1024];
        int fl = snprintf(full, sizeof(full), "%s/%s", dir, de->d_name);
        if (fl <= 0 || (size_t)fl >= sizeof(full)) continue;
        char rel_id[512];
        int rl = prefix[0]
            ? snprintf(rel_id, sizeof(rel_id), "%s-%s", prefix, de->d_name)
            : snprintf(rel_id, sizeof(rel_id), "%s", de->d_name);
        if (rl <= 0 || (size_t)rl >= sizeof(rel_id)) continue;
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth >= OS_LIN_APP_SCAN_MAX_DEPTH || *dirs_left <= 0) continue;
            bool loop = false;
            for (int k = 0; k <= depth; k++) {
                if (anc[k].dev == st.st_dev && anc[k].ino == st.st_ino) { loop = true; break; }
            }
            if (loop) continue;
            (*dirs_left)--;
            anc[depth + 1] = (DesktopDirIno){ .dev = st.st_dev, .ino = st.st_ino };
            if (!walk_desktop_rec(full, rel_id, depth + 1, anc, dirs_left, fn, ctx)) {
                closedir(d);
                return false;
            }
            continue;
        }
        size_t nl = strlen(de->d_name);
        if (S_ISREG(st.st_mode) && nl > 8u && strcmp(de->d_name + nl - 8u, ".desktop") == 0) {
            if (!fn(full, rel_id, (size_t)rl, &st, ctx)) {
                closedir(d);
                return false;
            }
        }
    }
    closedir(d);
    return true;
}

// Recursively visits .desktop files under an XDG applications/ directory up to
// OS_LIN_APP_SCAN_MAX_DEPTH, skipping symlink loops and forming the Freedesktop
// desktop-file ID by replacing '/' with '-' (e.g. wine/Programs/Foo.desktop -> wine-Programs-Foo.desktop).
bool os_lin_walk_desktop_dir(const char *root_dir, OsLinDesktopVisitFn fn, void *ctx) {
    if (!root_dir || !root_dir[0] || !fn) return true;
    struct stat rst;
    if (stat(root_dir, &rst) != 0 || !S_ISDIR(rst.st_mode)) return true;
    DesktopDirIno anc[OS_LIN_APP_SCAN_MAX_DEPTH + 1];
    anc[0] = (DesktopDirIno){ .dev = rst.st_dev, .ino = rst.st_ino };
    int dirs_left = OS_LIN_APP_SCAN_MAX_DIRS;
    return walk_desktop_rec(root_dir, "", 0, anc, &dirs_left, fn, ctx);
}

typedef struct {
    uint8_t             *buf;
    size_t               cap;
    size_t               off;
    uint32_t             found;
    const char          *root_dir;
    int                  prio;
    const char          *cur_desktop;
    const OsLinProcName *procs;
    size_t               nprocs;
    uint64_t            *seen_ids;
    uint32_t             seen_n;
} AppScanCtx;

static bool scan_app_visit(const char *full, const char *file_id, size_t file_id_len,
                           const struct stat *st, void *ud) {
    AppScanCtx *c = (AppScanCtx *)ud;
    uint64_t id_hash = os_lin_fnv1a_bytes((const uint8_t *)file_id, file_id_len);
    for (uint32_t si = 0; si < c->seen_n; si++) {
        if (c->seen_ids[si] == id_hash) return true;
    }
    if (c->seen_n < 2048u) c->seen_ids[c->seen_n++] = id_hash;
    FILE *f = fopen(full, "r");
    if (!f) return true;
    char line[1024];
    char name[256] = { 0 }, generic[256] = { 0 }, keywords[1024] = { 0 }, icon[256] = { 0 }, try_exec[256] = { 0 };
    char only_in[256] = { 0 }, not_in[256] = { 0 }, exec_line[512] = { 0 }, wm_class[128] = { 0 };
    bool nodisp = false, has_exec = false, bad_type = false, in_entry = false;
    while (fgets(line, sizeof(line), f)) {
        size_t ll = strlen(line);
        while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = 0;
        if (line[0] == '[') { in_entry = (strcmp(line, "[Desktop Entry]") == 0); continue; }
        if (!in_entry) continue;
        if (strncmp(line, "Name=", 5) == 0 && !name[0]) snprintf(name, sizeof(name), "%s", line + 5);
        else if (strncmp(line, "GenericName=", 12) == 0 && !generic[0]) snprintf(generic, sizeof(generic), "%s", line + 12);
        else if (strncmp(line, "Keywords=", 9) == 0 && !keywords[0]) snprintf(keywords, sizeof(keywords), "%s", line + 9);
        else if (strncmp(line, "Icon=", 5) == 0 && !icon[0]) snprintf(icon, sizeof(icon), "%s", line + 5);
        else if (strncmp(line, "Exec=", 5) == 0 && line[5]) {
            has_exec = true;
            if (!exec_line[0]) snprintf(exec_line, sizeof(exec_line), "%s", line + 5);
        }
        else if (strncmp(line, "StartupWMClass=", 15) == 0 && !wm_class[0]) snprintf(wm_class, sizeof(wm_class), "%s", line + 15);
        else if (strncmp(line, "TryExec=", 8) == 0 && !try_exec[0]) snprintf(try_exec, sizeof(try_exec), "%s", line + 8);
        else if (strncmp(line, "OnlyShowIn=", 11) == 0 && !only_in[0]) snprintf(only_in, sizeof(only_in), "%s", line + 11);
        else if (strncmp(line, "NotShowIn=", 10) == 0 && !not_in[0]) snprintf(not_in, sizeof(not_in), "%s", line + 10);
        else if (strncmp(line, "Type=", 5) == 0 && strcmp(line + 5, "Application") != 0) bad_type = true;
        else if (strcmp(line, "NoDisplay=true") == 0 || strcmp(line, "Hidden=true") == 0) nodisp = true;
    }
    fclose(f);
    if (nodisp || bad_type || !name[0] || !has_exec) return true;
    if (c->cur_desktop && c->cur_desktop[0]) {
        if (only_in[0] && !desktop_list_matches(only_in, c->cur_desktop)) return true;
        if (not_in[0] && desktop_list_matches(not_in, c->cur_desktop)) return true;
    }
    if (try_exec[0] && !(try_exec[0] == '/' ? access(try_exec, X_OK) == 0 : os_lin_has_cmd(try_exec))) return true;

    char desktop_id[256];
    size_t dl = file_id_len - 8u;
    if (dl >= sizeof(desktop_id)) dl = sizeof(desktop_id) - 1u;
    memcpy(desktop_id, file_id, dl);
    desktop_id[dl] = 0;

    char canon[4096];
    if (!realpath(full, canon)) snprintf(canon, sizeof(canon), "%s", full);

    long long mtime_s = st ? (long long)st->st_mtime : 0LL;
    bool is_running = false;
    if (c->nprocs > 0u) {
        OsLinAppTarget tgt;
        os_lin_parse_exec_target(exec_line, wm_class, &tgt);
        is_running = os_lin_any_proc_matches_target(c->procs, c->nprocs, &tgt);
    }
    c->off = linux_apps_append(
        c->buf, c->cap, c->off, full, canon, c->root_dir, desktop_id,
        name, generic, keywords, c->prio, icon[0] != 0, is_running, mtime_s
    );
    c->found++;
    return c->off + 1024u < c->cap;
}

// Scans XDG_DATA_HOME, XDG_DATA_DIRS, flatpak, and snap .desktop directories into the 11-column TSV:
//   full\tcanon\tparent\tdesktop_id\tname\tgeneric\tkeywords\tprio\thas_icon\trunning\tmtime
uint64_t gui2_linux_scan_apps_buf(uint8_t *buf, uint64_t cap) {
    if (!buf || cap == 0) return 0;
    Gui2LinuxAppDir dirs[GUI2_LINUX_MAX_APP_DIRS];
    int nd = gui2_linux_collect_app_dirs(NULL, true, dirs, GUI2_LINUX_MAX_APP_DIRS);

    OsLinProcName *procs = (OsLinProcName *)malloc(512u * sizeof(OsLinProcName));
    size_t nprocs = procs ? os_lin_collect_running_procs("/proc", geteuid(), getpid(), procs, 512u) : 0u;

    // Track seen desktop-file-ids in precedence order so a user Hidden=true/NoDisplay=true masks system entries.
    uint64_t seen_ids[2048];
    AppScanCtx ctx = {
        .buf = buf, .cap = (size_t)cap, .cur_desktop = getenv("XDG_CURRENT_DESKTOP"),
        .procs = procs, .nprocs = nprocs, .seen_ids = seen_ids,
    };
    for (int di = 0; di < nd; di++) {
        ctx.root_dir = dirs[di].dir;
        ctx.prio = dirs[di].prio;
        if (!os_lin_walk_desktop_dir(dirs[di].dir, scan_app_visit, &ctx)) break;
    }
    free(procs);
    if (os_lin_debug_on()) fprintf(stderr, "[" BRAND_CLI "] scan_apps: dirs=%d apps=%u bytes=%zu\n", nd, ctx.found, ctx.off);
    return (uint64_t)ctx.off;
}

void gui2_linux_run_doctor(void) {
    const char *wl = getenv("WAYLAND_DISPLAY");
    const char *x11 = getenv("DISPLAY");
    const char *xdg = getenv("XDG_DATA_DIRS");
    const char *term = getenv("TERMINAL");
    const char *rt = getenv("XDG_RUNTIME_DIR");
    printf(BRAND_CLI " linux doctor\n");
    printf("  WAYLAND_DISPLAY : %s\n", (wl && wl[0]) ? wl : "(unset)");
    printf("  DISPLAY         : %s\n", (x11 && x11[0]) ? x11 : "(unset)");
    printf("  XDG_RUNTIME_DIR : %s\n", (rt && rt[0]) ? rt : "(unset)");
    printf("  XDG_DATA_DIRS   : %s\n", (xdg && xdg[0]) ? xdg : "(default /usr/local/share:/usr/share)");
    printf("  TERMINAL        : %s\n", (term && term[0]) ? term : "(unset)");
    printf("  tools           : gio=%d xdg-open=%d wl-copy=%d wtype=%d xclip=%d xdotool=%d\n",
           os_lin_has_cmd("gio") ? 1 : 0, os_lin_has_cmd("xdg-open") ? 1 : 0,
           os_lin_has_cmd("wl-copy") ? 1 : 0, os_lin_has_cmd("wtype") ? 1 : 0,
           os_lin_has_cmd("xclip") ? 1 : 0, os_lin_has_cmd("xdotool") ? 1 : 0);
    uint8_t *buf = (uint8_t *)malloc(131072u);
    if (!buf) return;
    uint64_t n = gui2_linux_scan_apps_buf(buf, 131072u);
    buf[n < 131072u ? n : 131071u] = 0;
    uint32_t total = 0, icons_ok = 0, shown = 0;
    char *p = (char *)buf;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        if (*p) {
            total++;
            char *t1 = strchr(p, '\t');
            if (t1) *t1 = 0;
            char resolved[768] = { 0 };
            bool has_ic = gui2_linux_find_desktop_icon(p, resolved, sizeof(resolved));
            if (has_ic) icons_ok++;
            if (shown < 12) {
                printf("  app[%2u] %s -> icon=%s\n", shown, p, has_ic ? resolved : "(fallback tile)");
                shown++;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    printf("  summary         : %u apps scanned, %u/%u resolved real SVG/PNG icons\n", total, icons_ok, total);
    fflush(stdout);
    free(buf);
}

uint64_t switchblade_mac_scan_apps(const uint8_t *cache_path, uint64_t cache_len, uint8_t *buf, uint64_t cap) {
    (void)cache_path; (void)cache_len;
    return gui2_linux_scan_apps_buf(buf, cap);
}

uint64_t switchblade_mac_quicklook(uint64_t host, const uint8_t *p, uint64_t pl) { (void)host; return switchblade_mac_open_url(p, pl); }

uint64_t switchblade_mac_apps_for_file(const uint8_t *path, uint64_t path_len, uint8_t *out, uint64_t out_cap) {
    (void)path; (void)path_len; (void)out; (void)out_cap;
    return 0u;
}

uint64_t switchblade_mac_open_file_with(const uint8_t *file_path, uint64_t file_len, const uint8_t *app_path, uint64_t app_len) {
    (void)file_path; (void)file_len; (void)app_path; (void)app_len;
    return 0u;
}
