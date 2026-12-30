// Standalone regression test for libs/switchblade_host/mac/ctl_mac.m and the
// macOS self-update relaunch fd-inheritance contract (#357).
//
// Verifies:
//   1. switchblade_mac_ctl_start sets FD_CLOEXEC on the listening socket and wake pipe.
//   2. Accepted client sockets receive FD_CLOEXEC before ctl_handle_client runs.
//   3. A detached /bin/sh helper spawned before _exit(0) does not inherit the listening
//      socket, so a replacement process can bind the same control.sock while the helper
//      is still alive (both via FD_CLOEXEC alone and via POSIX_SPAWN_CLOEXEC_DEFAULT).
//   4. switchblade_mac_ctl_stop unlinks its socket before closing the listener and draining
//      in-flight clients, so it never unlinks a replacement socket bound during drain.
//
// Compile & run:
//   xcrun clang -std=c23 -fobjc-arc -O2 -Wall -Wextra -Werror \
//     -Ilibs/switchblade_host/mac -Ilibs/ui/mac \
//     -framework Cocoa -framework ApplicationServices -framework CoreGraphics \
//     tests/ctl_mac_test.m -o /tmp/sb_ctl_mac_test && /tmp/sb_ctl_mac_test
#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static _Atomic int g_accepted_fd_flags = -1;
static _Atomic int g_accepted_count = 0;

static int real_getpeereid(int fd, uid_t *euid, gid_t *egid) {
    return getpeereid(fd, euid, egid);
}

static int test_getpeereid(int fd, uid_t *euid, gid_t *egid) {
    int flags = fcntl(fd, F_GETFD, 0);
    atomic_store(&g_accepted_fd_flags, flags);
    atomic_fetch_add(&g_accepted_count, 1);
    return real_getpeereid(fd, euid, egid);
}

#define getpeereid test_getpeereid
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"
#include "ctl_mac.m"
#pragma clang diagnostic pop
#undef getpeereid

bool ax_allowed_everywhere(void) { return false; }

uint64_t switchblade_desktop_attached_host(uint64_t host) {
    return host;
}

void switchblade_desktop_notify_host(uint64_t host, int32_t menu_a) {
    (void)host;
    (void)menu_a;
}

NSString *gui2_subtask_run_blocking(
    NSString *exe_path,
    NSArray<NSString *> *args,
    NSData *stdin_data,
    NSString *cwd_str,
    NSString *fallback_cwd,
    NSDictionary<NSString *, NSString *> *extra_env,
    double timeout_s,
    int *exit_code
) {
    (void)exe_path; (void)args; (void)stdin_data; (void)cwd_str;
    (void)fallback_cwd; (void)extra_env; (void)timeout_s;
    if (exit_code) *exit_code = 1;
    return @"";
}

static void sleep_ms(int ms) {
    struct timespec ts = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

static bool wait_for_pid_file(const char *path, pid_t *out_pid) {
    for (int i = 0; i < 200; i++) {
        FILE *fp = fopen(path, "r");
        if (fp) {
            long pid = 0;
            int got = fscanf(fp, "%ld", &pid);
            fclose(fp);
            if (got == 1 && pid > 1) {
                *out_pid = (pid_t)pid;
                return true;
            }
        }
        sleep_ms(10);
    }
    return false;
}

static int spawn_detached_sleeper(const char *pid_file, short spawn_flags) {
    static const char *kScript = "printf '%d\\n' \"$$\" > \"$1.tmp\" && mv \"$1.tmp\" \"$1\" && sleep 10";
    char *argv[] = {
        "/bin/sh", "-c", (char *)kScript, "sb-ctl-test-helper", (char *)pid_file, NULL
    };
    posix_spawnattr_t attr;
    assert(posix_spawnattr_init(&attr) == 0);
    assert(posix_spawnattr_setflags(&attr, spawn_flags) == 0);
    posix_spawn_file_actions_t fa;
    assert(posix_spawn_file_actions_init(&fa) == 0);
    assert(posix_spawn_file_actions_addopen(&fa, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0);
    assert(posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) == 0);
    assert(posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0);
    pid_t child = 0;
    int sp = posix_spawn(&child, "/bin/sh", &fa, &attr, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    return sp;
}

static int connect_unix(const char *sock_path) {
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    assert(strlen(sock_path) < sizeof(addr.sun_path));
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(fd >= 0);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        int err = errno;
        close(fd);
        errno = err;
        return -1;
    }
    return fd;
}

static int run_old_instance_child(const char *mode, const char *sock_path, const char *pid_file) {
    if (strcmp(mode, "ctl-setsid-only") == 0) {
        // Start the real control server, then spawn a helper WITHOUT POSIX_SPAWN_CLOEXEC_DEFAULT
        // and _exit(0) without calling ctl_stop. FD_CLOEXEC alone must keep the socket uninherited.
        if (switchblade_mac_ctl_start(1, (const uint8_t *)sock_path, strlen(sock_path)) != 1) {
            return 2;
        }
        if (spawn_detached_sleeper(pid_file, POSIX_SPAWN_SETSID) != 0) return 3;
    } else if (strcmp(mode, "raw-cloexec-default") == 0) {
        // Create a raw listening socket WITHOUT FD_CLOEXEC, then spawn with the updater's
        // POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT flags and _exit(0).
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
        int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (lfd < 0) return 4;
        if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) != 0) return 5;
        if (listen(lfd, 8) != 0) return 6;
        if (spawn_detached_sleeper(pid_file, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT) != 0) return 7;
    } else {
        return 8;
    }
    pid_t helper_pid = 0;
    if (!wait_for_pid_file(pid_file, &helper_pid)) return 9;
    _exit(0);
}

static void run_relaunch_handoff_case(const char *self_exe, const char *dir, const char *mode) {
    char sock_path[256];
    char pid_file[256];
    snprintf(sock_path, sizeof(sock_path), "%s/%s.sock", dir, mode);
    snprintf(pid_file, sizeof(pid_file), "%s/%s.pid", dir, mode);

    char *argv[] = {
        (char *)self_exe, "--old-instance", (char *)mode, sock_path, pid_file, NULL
    };
    pid_t old_pid = 0;
    assert(posix_spawn(&old_pid, self_exe, NULL, NULL, argv, environ) == 0);
    int status = 0;
    assert(waitpid(old_pid, &status, 0) == old_pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    pid_t helper_pid = 0;
    assert(wait_for_pid_file(pid_file, &helper_pid));
    // Helper is still alive, just like update_mac.m's `sleep 2` window.
    assert(kill(helper_pid, 0) == 0);

    // Replacement process must be able to take over the stale socket immediately.
    assert(switchblade_mac_ctl_start(1, (const uint8_t *)sock_path, strlen(sock_path)) == 1);
    assert(switchblade_mac_ctl_stop(1) == 1);

    struct stat st;
    assert(lstat(sock_path, &st) == -1 && errno == ENOENT);

    // Clean up the detached helper process group (it ran with POSIX_SPAWN_SETSID).
    (void)kill(-helper_pid, SIGTERM);
    (void)kill(helper_pid, SIGTERM);
    (void)unlink(pid_file);
}

static void *stop_thread_main(void *arg) {
    (void)arg;
    assert(switchblade_mac_ctl_stop(1) == 1);
    return NULL;
}

static void test_cloexec_and_stop_unlink_order(const char *dir) {
    char sock_path[256];
    snprintf(sock_path, sizeof(sock_path), "%s/control.sock", dir);

    assert(switchblade_mac_ctl_start(1, (const uint8_t *)sock_path, strlen(sock_path)) == 1);

    pthread_mutex_lock(&g_ctl_mu);
    int lfd = g_ctl_listen_fd;
    int wr = g_ctl_wake_pipe[0];
    int ww = g_ctl_wake_pipe[1];
    pthread_mutex_unlock(&g_ctl_mu);

    assert(lfd >= 0 && (fcntl(lfd, F_GETFD, 0) & FD_CLOEXEC) != 0);
    assert(wr >= 0 && (fcntl(wr, F_GETFD, 0) & FD_CLOEXEC) != 0);
    assert(ww >= 0 && (fcntl(ww, F_GETFD, 0) & FD_CLOEXEC) != 0);

    // Connect a client and hold it open without sending a newline so ctl_handle_client
    // stays in flight inside recv().
    atomic_store(&g_accepted_fd_flags, -1);
    atomic_store(&g_accepted_count, 0);
    int cfd = connect_unix(sock_path);
    assert(cfd >= 0);
    for (int i = 0; i < 200 && atomic_load(&g_accepted_count) == 0; i++) sleep_ms(10);
    assert(atomic_load(&g_accepted_count) == 1);
    int cflags = atomic_load(&g_accepted_fd_flags);
    assert(cflags >= 0 && (cflags & FD_CLOEXEC) != 0);

    // Stop from a background thread; the socket path must be unlinked before the
    // in-flight client finishes draining, and a replacement socket bound at the same
    // path during the drain must survive when ctl_stop returns.
    pthread_t stop_th;
    assert(pthread_create(&stop_th, NULL, stop_thread_main, NULL) == 0);
    struct stat st;
    bool unlinked = false;
    for (int i = 0; i < 200; i++) {
        if (lstat(sock_path, &st) == -1 && errno == ENOENT) {
            unlinked = true;
            break;
        }
        sleep_ms(5);
    }
    assert(unlinked);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
    int repl_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(repl_fd >= 0);
    assert(bind(repl_fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);

    // Release the in-flight client so ctl_stop completes immediately.
    close(cfd);
    assert(pthread_join(stop_th, NULL) == 0);

    // Replacement socket must still be present.
    assert(lstat(sock_path, &st) == 0 && S_ISSOCK(st.st_mode));
    close(repl_fd);
    assert(unlink(sock_path) == 0);
}

int main(int argc, char **argv) {
    if (argc == 5 && strcmp(argv[1], "--old-instance") == 0) {
        return run_old_instance_child(argv[2], argv[3], argv[4]);
    }
    @autoreleasepool {
        char tmpl[] = "/tmp/sb-ctl-test-XXXXXX";
        char *dir = mkdtemp(tmpl);
        assert(dir != NULL);

        test_cloexec_and_stop_unlink_order(dir);
        run_relaunch_handoff_case(argv[0], dir, "ctl-setsid-only");
        run_relaunch_handoff_case(argv[0], dir, "raw-cloexec-default");

        assert(rmdir(dir) == 0);
        printf("ctl_mac_test: ok\n");
    }
    return 0;
}
