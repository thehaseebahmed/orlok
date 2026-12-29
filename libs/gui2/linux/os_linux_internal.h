// Internal shared definitions for Switchblade Linux OS services (libs/gui2/linux/os_linux*.c).
// Non-inline internal symbols use the os_lin_* prefix to keep the public ABI namespace clean.
#pragma once

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "gui2_linux.h"
#include "brand.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    pthread_mutex_t mu;
    char          **items;
    int             cap;
    int             head;
    int             tail;
    int             count;
} OsLinStrRing;

void     os_lin_detach_stdio(void);
void     os_lin_ring_push(OsLinStrRing *r, char *rec, bool drop_oldest);
uint64_t os_lin_ring_drain(OsLinStrRing *r, uint8_t *buf, uint64_t cap, bool reject_trunc);
bool     os_lin_mkdir_p_0700(const char *dir);
bool     os_lin_mkdir_parent_0700(const char *file_path);
void     os_lin_write_all_fd(int fd, const void *buf, size_t len);
int      os_lin_move_fd_above_stdio_cloexec(int fd);
bool     os_lin_has_terminal(void);
bool     os_lin_spawn_detached_exec(const char *exact_path, char *const argv[], const char *work_dir, bool in_terminal, size_t argc);
uint32_t os_lin_proc_cpu_x10(uint64_t pid, uint64_t now_ns);
void     switchblade_http_shutdown(uint64_t host);

static inline uint64_t os_lin_mono_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000uLL + (uint64_t)ts.tv_nsec;
}

static inline void os_lin_cstr_from_slice(char *dst, size_t dst_sz, const uint8_t *p, uint64_t len) {
    if (!dst || dst_sz == 0) return;
    size_t n = gui2_linux_utf8_floor(p, (size_t)len, dst_sz - 1u);
    if (p && n > 0) memcpy(dst, p, n);
    dst[n] = 0;
}

static inline bool os_lin_file_is_regular_exec(const char *path) {
    if (!path || !path[0]) return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0111) != 0 && access(path, X_OK) == 0;
}

static inline bool os_lin_has_cmd(const char *cmd) {
    return gui2_linux_has_cmd(cmd);
}

static inline bool os_lin_debug_on(void) {
    const char *v = brand_getenv("ORLOK_DEBUG", "SWITCHBLADE_DEBUG");
    return v && v[0] && v[0] != '0';
}

static inline pid_t os_lin_waitpid_nointr(pid_t pid, int *status_out, int flags) {
    pid_t wr;
    do {
        wr = waitpid(pid, status_out, flags);
    } while (wr < 0 && errno == EINTR);
    return wr;
}

static inline uint64_t os_lin_fnv1a_bytes(const uint8_t *p, size_t n) {
    uint64_t h = 14695981039346656037uLL;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211uLL; }
    return h ? h : 1uLL;
}

static inline double os_lin_parse_f64_simple(const char *s, const char **end_out) {
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') { s++; }
    double v = 0.0;
    while (*s >= '0' && *s <= '9') { v = v * 10.0 + (double)(*s - '0'); s++; }
    if (*s == '.') {
        s++;
        double f = 0.1;
        while (*s >= '0' && *s <= '9') { v += (double)(*s - '0') * f; f *= 0.1; s++; }
    }
    if (end_out) *end_out = s;
    return neg ? -v : v;
}

static inline void os_lin_trim_nl(char *s) {
    size_t l = strlen(s);
    while (l > 0 && (s[l - 1] == '\n' || s[l - 1] == '\r' || s[l - 1] == ' ')) s[--l] = 0;
}

static inline void os_lin_trim_clean(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    size_t i = 0, o = 0;
    bool prev_sp = true;
    while (i < len) {
        unsigned char c = (unsigned char)s[i++];
        if (c == '\t' || c == '\r' || c == '\n' || c < 0x20u || c == 0x7Fu) c = ' ';
        if (c == ' ') {
            if (!prev_sp) { s[o++] = ' '; prev_sp = true; }
        } else {
            s[o++] = (char)c;
            prev_sp = false;
        }
    }
    while (o > 0 && s[o - 1] == ' ') o--;
    s[o] = 0;
}

static inline int os_lin_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
