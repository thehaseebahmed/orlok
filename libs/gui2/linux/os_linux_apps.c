// Linux .desktop application catalog scanner, launcher, doctor diagnostics, and /proc lifecycle.
#define _GNU_SOURCE
#include "os_linux_internal.h"

// ============================================================================
// URL / App launching & .desktop scanning + /proc processes
// ============================================================================
// Parse a Freedesktop Desktop Entry Exec= line directly into argv[] (no Bourne shell).
static size_t parse_desktop_exec_argv(const char *exec_line, char *pool, size_t pool_sz, char **argv, size_t max_args) {
    size_t argc = 0;
    size_t p = 0;
    size_t i = 0;
    while (exec_line[i] && argc + 1 < max_args) {
        while (exec_line[i] == ' ' || exec_line[i] == '\t') i++;
        if (!exec_line[i]) break;
        size_t tok_start = p;
        char quote = 0;
        bool has_field_code = false;
        while (exec_line[i]) {
            char c = exec_line[i];
            if (quote) {
                if (quote == '"' && c == '\\' && exec_line[i + 1]) {
                    char next = exec_line[i + 1];
                    if (next == '"' || next == '`' || next == '$' || next == '\\') {
                        if (p + 1 < pool_sz) pool[p++] = next;
                        i += 2;
                        continue;
                    }
                }
                if (c == quote) { quote = 0; i++; continue; }
            } else {
                if (c == ' ' || c == '\t') break;
                if (c == '"' || c == '\'') { quote = c; i++; continue; }
                if (c == '\\' && exec_line[i + 1]) {
                    if (p + 1 < pool_sz) pool[p++] = exec_line[i + 1];
                    i += 2;
                    continue;
                }
            }
            if (c == '%' && exec_line[i + 1]) {
                if (exec_line[i + 1] == '%') {
                    if (p + 1 < pool_sz) pool[p++] = '%';
                    i += 2;
                    continue;
                }
                has_field_code = true;
                i += 2;
                continue;
            }
            if (p + 1 < pool_sz) pool[p++] = c;
            i++;
        }
        if (has_field_code) {
            p = tok_start;
            continue;
        }
        if (p >= pool_sz) break;
        pool[p++] = '\0';
        argv[argc++] = pool + tok_start;
    }
    argv[argc] = NULL;
    return argc;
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

uint64_t switchblade_mac_open_url(const uint8_t *url, uint64_t url_len) {
    char u[1024]; os_lin_cstr_from_slice(u, sizeof(u), url, url_len);
    if (!u[0]) return 0u;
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
            size_t argc = parse_desktop_exec_argv(exec_line, pool, sizeof(pool), argv, 64u);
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

typedef struct {
    char dir[512];
    int  prio;
} LinuxAppsDir;

static void linux_apps_add_dir(LinuxAppsDir *dirs, int *nd, int max_d, const char *dir, int prio) {
    if (!dir || !dir[0] || *nd >= max_d) return;
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    for (int i = 0; i < *nd; i++) {
        if (strcmp(dirs[i].dir, dir) == 0) return;
    }
    snprintf(dirs[*nd].dir, sizeof(dirs[*nd].dir), "%s", dir);
    dirs[*nd].prio = prio;
    (*nd)++;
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
    bool has_icon, long long mtime_s
) {
    if (off >= cap) return off;
    char f_name[512], f_generic[512], f_kws[1024];
    linux_tsv_field(f_name, sizeof(f_name), name, false);
    linux_tsv_field(f_generic, sizeof(f_generic), generic, false);
    linux_tsv_field(f_kws, sizeof(f_kws), keywords, true);
    int w = snprintf(
        (char *)buf + off, cap - off, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t0\t%lld\n",
        full, canon, parent, desktop_id, f_name, f_generic, f_kws, prio, has_icon ? 1 : 0, mtime_s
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

// Scans XDG_DATA_HOME, XDG_DATA_DIRS, flatpak, and snap .desktop directories into the 11-column TSV:
//   full\tcanon\tparent\tdesktop_id\tname\tgeneric\tkeywords\tprio\thas_icon\trunning\tmtime
uint64_t gui2_linux_scan_apps_buf(uint8_t *buf, uint64_t cap) {
    if (!buf || cap == 0) return 0;
    LinuxAppsDir dirs[24];
    int nd = 0;
    char tmp[1024];
    const char *home = getenv("HOME");
    const char *xdg_home = getenv("XDG_DATA_HOME");
    if (xdg_home && xdg_home[0] == '/') {
        snprintf(tmp, sizeof(tmp), "%s/applications", xdg_home);
        linux_apps_add_dir(dirs, &nd, 24, tmp, 3);
    } else if (home && home[0]) {
        snprintf(tmp, sizeof(tmp), "%s/.local/share/applications", home);
        linux_apps_add_dir(dirs, &nd, 24, tmp, 3);
    }
    const char *xdg_dirs = getenv("XDG_DATA_DIRS");
    if (!xdg_dirs || !xdg_dirs[0]) xdg_dirs = "/usr/local/share:/usr/share";
    const char *xp = xdg_dirs;
    while (*xp) {
        const char *col = strchr(xp, ':');
        size_t l = col ? (size_t)(col - xp) : strlen(xp);
        if (l > 0 && l + 16 < sizeof(tmp)) {
            while (l > 1 && xp[l - 1] == '/') l--;
            memcpy(tmp, xp, l);
            strcpy(tmp + l, "/applications");
            linux_apps_add_dir(dirs, &nd, 24, tmp, 2);
        }
        if (!col) break;
        xp = col + 1;
    }
    if (xdg_home && xdg_home[0] == '/') {
        snprintf(tmp, sizeof(tmp), "%s/flatpak/exports/share/applications", xdg_home);
        linux_apps_add_dir(dirs, &nd, 24, tmp, 2);
    } else if (home && home[0]) {
        snprintf(tmp, sizeof(tmp), "%s/.local/share/flatpak/exports/share/applications", home);
        linux_apps_add_dir(dirs, &nd, 24, tmp, 2);
    }
    linux_apps_add_dir(dirs, &nd, 24, "/var/lib/flatpak/exports/share/applications", 2);
    linux_apps_add_dir(dirs, &nd, 24, "/usr/local/share/applications", 2);
    linux_apps_add_dir(dirs, &nd, 24, "/usr/share/applications", 1);
    linux_apps_add_dir(dirs, &nd, 24, "/var/lib/snapd/desktop/applications", 1);

    const char *cur_desktop = getenv("XDG_CURRENT_DESKTOP");
    // Track seen desktop-file-ids in precedence order so a user Hidden=true/NoDisplay=true masks system entries.
    uint64_t seen_ids[2048];
    uint32_t seen_n = 0;
    size_t off = 0;
    uint32_t found = 0;
    for (int di = 0; di < nd; di++) {
        DIR *d = opendir(dirs[di].dir);
        if (!d) continue;
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            size_t nl = strlen(de->d_name);
            if (nl <= 8u || de->d_name[0] == '.' || strcmp(de->d_name + nl - 8u, ".desktop") != 0) continue;
            uint64_t id_hash = os_lin_fnv1a_bytes((const uint8_t *)de->d_name, nl);
            bool dup = false;
            for (uint32_t si = 0; si < seen_n; si++) {
                if (seen_ids[si] == id_hash) { dup = true; break; }
            }
            if (dup) continue;
            if (seen_n < 2048u) seen_ids[seen_n++] = id_hash;
            char full[1024];
            int fl = snprintf(full, sizeof(full), "%s/%s", dirs[di].dir, de->d_name);
            if (fl <= 0 || (size_t)fl >= sizeof(full)) continue;
            FILE *f = fopen(full, "r");
            if (!f) continue;
            char line[1024];
            char name[256] = { 0 }, generic[256] = { 0 }, keywords[1024] = { 0 }, icon[256] = { 0 }, try_exec[256] = { 0 };
            char only_in[256] = { 0 }, not_in[256] = { 0 };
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
                else if (strncmp(line, "Exec=", 5) == 0 && line[5]) has_exec = true;
                else if (strncmp(line, "TryExec=", 8) == 0 && !try_exec[0]) snprintf(try_exec, sizeof(try_exec), "%s", line + 8);
                else if (strncmp(line, "OnlyShowIn=", 11) == 0 && !only_in[0]) snprintf(only_in, sizeof(only_in), "%s", line + 11);
                else if (strncmp(line, "NotShowIn=", 10) == 0 && !not_in[0]) snprintf(not_in, sizeof(not_in), "%s", line + 10);
                else if (strncmp(line, "Type=", 5) == 0 && strcmp(line + 5, "Application") != 0) bad_type = true;
                else if (strcmp(line, "NoDisplay=true") == 0 || strcmp(line, "Hidden=true") == 0) nodisp = true;
            }
            fclose(f);
            if (nodisp || bad_type || !name[0] || !has_exec) continue;
            if (cur_desktop && cur_desktop[0]) {
                if (only_in[0] && !desktop_list_matches(only_in, cur_desktop)) continue;
                if (not_in[0] && desktop_list_matches(not_in, cur_desktop)) continue;
            }
            if (try_exec[0] && !(try_exec[0] == '/' ? access(try_exec, X_OK) == 0 : os_lin_has_cmd(try_exec))) continue;

            char desktop_id[256];
            size_t dl = nl - 8u;
            if (dl >= sizeof(desktop_id)) dl = sizeof(desktop_id) - 1u;
            memcpy(desktop_id, de->d_name, dl);
            desktop_id[dl] = 0;

            char canon[4096];
            if (!realpath(full, canon)) snprintf(canon, sizeof(canon), "%s", full);

            struct stat st;
            long long mtime_s = (stat(full, &st) == 0) ? (long long)st.st_mtime : 0LL;

            off = linux_apps_append(
                buf, (size_t)cap, off, full, canon, dirs[di].dir, desktop_id,
                name, generic, keywords, dirs[di].prio, icon[0] != 0, mtime_s
            );
            found++;
            if (off + 1024u >= (size_t)cap) { closedir(d); return (uint64_t)off; }
        }
        closedir(d);
    }
    if (os_lin_debug_on()) fprintf(stderr, "[" BRAND_CLI "] scan_apps: dirs=%d apps=%u bytes=%zu\n", nd, found, off);
    return (uint64_t)off;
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

uint64_t switchblade_mac_running_apps(uint8_t *buf, uint64_t cap) { (void)buf;(void)cap; return 0; }
uint64_t switchblade_mac_kill_process(uint64_t host, uint64_t pid, uint64_t force) {
    (void)host;
    pid_t target = (pid_t)pid;
    if (pid <= 1uLL || target <= 1 || (uint64_t)target != pid || target == getpid()) return 0u;
    return kill(target, force ? SIGKILL : SIGTERM) == 0 ? 1u : 0u;
}

typedef struct {
    char  spec[1024];
    pid_t pids[32];
    int   npids;
} LinuxRestartJob;

static void *linux_restart_app_thread(void *arg) {
    LinuxRestartJob *job = (LinuxRestartJob *)arg;
    bool all_done = false;
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 50000000L };
    for (int step = 0; step <= 80; step++) {
        bool alive = false;
        for (int i = 0; i < job->npids; i++) {
            if (job->pids[i] > 1 && !(kill(job->pids[i], 0) != 0 && errno == ESRCH)) {
                alive = true;
                break;
            }
        }
        if (!alive) {
            all_done = true;
            break;
        }
        if (step < 80) nanosleep(&ts, NULL);
    }
    if (all_done && job->spec[0]) {
        (void)switchblade_mac_open_app_url((const uint8_t *)job->spec, (uint64_t)strlen(job->spec));
    }
    free(job);
    return NULL;
}

static void linux_extract_exec_basename(const char *spec, char *out, size_t out_sz) {
    out[0] = 0;
    size_t slen = strlen(spec);
    char exec_line[1024] = { 0 };
    if (slen > 8 && strcmp(spec + slen - 8, ".desktop") == 0) {
        FILE *f = fopen(spec, "r");
        if (f) {
            char line[1024];
            bool in_entry = false;
            while (fgets(line, sizeof(line), f)) {
                size_t ll = strlen(line);
                while (ll > 0 && (line[ll - 1] == '\n' || line[ll - 1] == '\r')) line[--ll] = 0;
                if (line[0] == '[') { in_entry = (strcmp(line, "[Desktop Entry]") == 0); continue; }
                if (in_entry && strncmp(line, "Exec=", 5) == 0) {
                    snprintf(exec_line, sizeof(exec_line), "%s", line + 5);
                    break;
                }
            }
            fclose(f);
        }
    } else {
        snprintf(exec_line, sizeof(exec_line), "%s", spec);
    }
    char pool[1024];
    char *argv[4];
    size_t argc = parse_desktop_exec_argv(exec_line, pool, sizeof(pool), argv, 4u);
    if (argc == 0 || !argv[0][0]) { out[0] = 0; return; }
    const char *base = strrchr(argv[0], '/');
    base = base ? (base + 1) : argv[0];
    snprintf(out, out_sz, "%s", base);
}

int64_t switchblade_mac_app_lifecycle(const uint8_t *path_or_bid, uint64_t len, uint64_t op) {
    if (!path_or_bid || len == 0 || len >= 1024) return 0;
    if (op < SWITCHBLADE_APP_OP_QUIT || op > SWITCHBLADE_APP_OP_QUIT_STATUS) return 0;
    bool tracked = op == SWITCHBLADE_APP_OP_TRACK_QUIT || op == SWITCHBLADE_APP_OP_TRACK_FORCE_QUIT;
    if (op == SWITCHBLADE_APP_OP_HIDE || op == SWITCHBLADE_APP_OP_UNHIDE) return 0;

    char spec[1024];
    os_lin_cstr_from_slice(spec, sizeof(spec), path_or_bid, len);
    // Poll only the original proc entries, not a new scan of every process on every tick.
    static char quit_spec[1024];
    static struct { char dir[64]; ino_t inode; } quitting[32];
    static int quit_count;
    if (op == SWITCHBLADE_APP_OP_QUIT_STATUS) {
        if (!quit_count || strcmp(quit_spec, spec) != 0) return 0;
        for (int i = 0; i < quit_count; i++) {
            struct stat st;
            if (stat(quitting[i].dir, &st) == 0) {
                if (st.st_ino == quitting[i].inode) return 1;
            } else if (errno != ENOENT) return 0;
        }
        quit_count = 0;
        return 2;
    }
    char target_bin[256];
    linux_extract_exec_basename(spec, target_bin, sizeof(target_bin));
    if (!target_bin[0] || strcmp(target_bin, BRAND_CLI) == 0 || strcmp(target_bin, BRAND_CLI_DEV) == 0 || strcmp(target_bin, "switchblade") == 0 || strcmp(target_bin, "switchblade-dev") == 0) {
        return 0;
    }

    DIR *d = opendir("/proc");
    if (!d) return 0;
    pid_t self_pid = getpid();
    uid_t my_uid = getuid();
    pid_t matched[32];
    int nmatched = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && nmatched < 32) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        uint64_t p64 = gui2_parse_u64(de->d_name, NULL);
        if (p64 <= 1 || (pid_t)p64 == self_pid) continue;
        char pdir[64];
        snprintf(pdir, sizeof(pdir), "/proc/%llu", (unsigned long long)p64);
        struct stat st;
        if (stat(pdir, &st) != 0 || st.st_uid != my_uid) continue;
        char epath[96], exe[512] = { 0 };
        snprintf(epath, sizeof(epath), "/proc/%llu/exe", (unsigned long long)p64);
        ssize_t el = readlink(epath, exe, sizeof(exe) - 1);
        if (el > 0) exe[el] = 0;
        const char *ebase = strrchr(exe, '/');
        ebase = ebase ? (ebase + 1) : exe;
        bool hit = (ebase[0] && strcmp(ebase, target_bin) == 0);
        if (!hit) {
            char cpath[96], comm[128] = { 0 };
            snprintf(cpath, sizeof(cpath), "/proc/%llu/comm", (unsigned long long)p64);
            FILE *cf = fopen(cpath, "r");
            if (cf) {
                if (fgets(comm, sizeof(comm), cf)) {
                    size_t cl = strlen(comm);
                    while (cl > 0 && (comm[cl - 1] == '\n' || comm[cl - 1] == '\r')) comm[--cl] = 0;
                }
                fclose(cf);
            }
            if (comm[0] && strncmp(comm, target_bin, 15) == 0) hit = true;
        }
        if (hit && tracked) {
            snprintf(quitting[nmatched].dir, sizeof(quitting[nmatched].dir), "%s", pdir);
            quitting[nmatched].inode = st.st_ino;
        }
        if (hit) matched[nmatched++] = (pid_t)p64;
    }
    closedir(d);

    if (tracked) {
        quit_count = nmatched;
        snprintf(quit_spec, sizeof(quit_spec), "%s", spec);
        if (!nmatched) return 3;
        op = op == SWITCHBLADE_APP_OP_TRACK_QUIT ? SWITCHBLADE_APP_OP_QUIT : SWITCHBLADE_APP_OP_FORCE_QUIT;
    }
    if (op == SWITCHBLADE_APP_OP_QUIT || op == SWITCHBLADE_APP_OP_FORCE_QUIT) {
        int sig = (op == SWITCHBLADE_APP_OP_FORCE_QUIT) ? SIGKILL : SIGTERM;
        int64_t acted = 0;
        for (int i = 0; i < nmatched; i++) {
            if (kill(matched[i], sig) == 0) acted = 1;
            else if (tracked && errno == EPERM) return -1;
        }
        return acted;
    }

    if (op == SWITCHBLADE_APP_OP_RESTART) {
        if (nmatched == 0) {
            struct stat st;
            if (stat(spec, &st) == 0) {
                return switchblade_mac_open_app_url(path_or_bid, len) ? 1 : 0;
            }
            return 0;
        }
        int64_t signaled = 0;
        for (int i = 0; i < nmatched; i++) {
            if (kill(matched[i], SIGTERM) == 0) signaled = 1;
        }
        if (!signaled) return 0;
        LinuxRestartJob *job = (LinuxRestartJob *)calloc(1, sizeof(LinuxRestartJob));
        if (!job) return 1;
        snprintf(job->spec, sizeof(job->spec), "%s", spec);
        job->npids = nmatched;
        memcpy(job->pids, matched, (size_t)nmatched * sizeof(pid_t));
        pthread_t th;
        if (pthread_create(&th, NULL, linux_restart_app_thread, job) == 0) {
            pthread_detach(th);
        } else {
            free(job);
        }
        return 1;
    }
    return 0;
}

uint64_t switchblade_mac_list_processes(uint64_t host, uint8_t *buf, uint64_t cap) {
    (void)host;
    if (!buf || cap == 0) return 0;
    DIR *d = opendir("/proc");
    if (!d) return 0;
    size_t off = 0;
    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (page_kb <= 0) page_kb = 4;
    uint64_t now_ns = os_lin_mono_ns();
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        uint64_t pid = gui2_parse_u64(de->d_name, NULL);
        if (pid <= 1) continue;
        char cpath[128], comm[128] = { 0 };
        snprintf(cpath, sizeof(cpath), "/proc/%llu/comm", (unsigned long long)pid);
        FILE *cf = fopen(cpath, "r");
        if (!cf) continue;
        if (fgets(comm, sizeof(comm), cf)) {
            size_t cl = strlen(comm);
            while (cl > 0 && (comm[cl - 1] == '\n' || comm[cl - 1] == '\r')) comm[--cl] = 0;
        }
        fclose(cf);
        if (!comm[0]) continue;
        uint64_t rss_pages = 0;
        char spath[128]; snprintf(spath, sizeof(spath), "/proc/%llu/statm", (unsigned long long)pid);
        FILE *sf = fopen(spath, "r");
        if (sf) {
            char sb[128];
            if (fgets(sb, sizeof(sb), sf)) {
                const char *after = sb;
                (void)gui2_parse_u64(sb, &after);
                rss_pages = gui2_parse_u64(after, NULL);
            }
            fclose(sf);
        }
        uint64_t mem_mb = (rss_pages * (uint64_t)page_kb) / 1024uLL;
        char epath[128], exe[256] = { 0 };
        snprintf(epath, sizeof(epath), "/proc/%llu/exe", (unsigned long long)pid);
        ssize_t el = readlink(epath, exe, sizeof(exe) - 1);
        if (el > 0) exe[el] = 0;
        uint32_t cpu_x10 = os_lin_proc_cpu_x10(pid, now_ns);
        int w = snprintf((char *)buf + off, (size_t)cap - off, "%llu\t%u\t%llu\t0\t%s\t%s\n",
                         (unsigned long long)pid, cpu_x10, (unsigned long long)mem_mb, comm, exe);
        if (w > 0 && off + (size_t)w < cap) off += (size_t)w;
        else break;
    }
    closedir(d);
    return (uint64_t)off;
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
