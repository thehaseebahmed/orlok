// End-to-end macOS Storage walk regression test for SF_DATALESS folders,
// EDEADLK errors, and per-thread dataless materialization policy.
//
// Run on macOS:
//   xcrun clang -std=c23 -fobjc-arc -O2 -Wall -Wextra -Werror \
//     -Ilibs/switchblade_host/mac -Ilibs/ui/mac -framework Cocoa \
//     tests/storage_dataless_mac_test.m -o /tmp/sb_storage_dataless_test && /tmp/sb_storage_dataless_test

#import <Foundation/Foundation.h>
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/vnode.h>
#include <unistd.h>
#include "storage_cleanup.h"
#include "switchblade_internal.h"
#include "switchblade_mac_util.h"

static _Atomic bool hook_active;
static _Atomic bool hook_root_dataless;
static _Atomic bool hook_force_plain_root;
static _Atomic int hook_root_open_calls;
static _Atomic int hook_cloud_openat_calls;
static _Atomic int hook_policy_violations;
static _Atomic int hook_bulk_calls;
static _Atomic int hook_helper_calls;
static ino_t hook_root_ino;
static ino_t hook_deadlk_list_ino;
static pthread_t hook_main_thread;

static int hook_lstat(const char *path, struct stat *st) {
    int rc = lstat(path, st);
    if (rc == 0 && atomic_load(&hook_active) && atomic_load(&hook_root_dataless))
        st->st_flags |= SF_DATALESS;
    return rc;
}

static int hook_open(const char *path, int flags) {
    if (atomic_load(&hook_active)) atomic_fetch_add(&hook_root_open_calls, 1);
    return open(path, flags);
}

static int hook_openat(int fd, const char *name, int flags) {
    if (atomic_load(&hook_active)) {
        if (!strcmp(name, "cloud_dir")) {
            atomic_fetch_add(&hook_cloud_openat_calls, 1);
            errno = EIO;
            return -1;
        }
        if (!strcmp(name, "deadlk_open")) {
            errno = EDEADLK;
            return -1;
        }
    }
    return openat(fd, name, flags);
}

static int hook_fstatat(int fd, const char *name, struct stat *st, int flags) {
    int rc = fstatat(fd, name, st, flags);
    if (rc == 0 && atomic_load(&hook_active) &&
        (!strcmp(name, "cloud_dir") || !strcmp(name, "cloud_file"))) {
        st->st_flags |= SF_DATALESS;
    }
    return rc;
}

static int hook_getattrlistbulk(int fd, void *req, void *buf, size_t cap, uint64_t opts) {
    if (atomic_load(&hook_active)) {
        int pol = getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD);
        if (pol != IOPOL_MATERIALIZE_DATALESS_FILES_OFF)
            atomic_fetch_add(&hook_policy_violations, 1);
        atomic_fetch_add(&hook_bulk_calls, 1);
        if (!pthread_equal(pthread_self(), hook_main_thread))
            atomic_fetch_add(&hook_helper_calls, 1);
        struct stat st;
        if (fstat(fd, &st) == 0) {
            if (atomic_load(&hook_force_plain_root) && st.st_ino == hook_root_ino) {
                errno = ENOTSUP;
                return -1;
            }
            if (hook_deadlk_list_ino && st.st_ino == hook_deadlk_list_ino) {
                errno = EDEADLK;
                return -1;
            }
        }
    }
    return getattrlistbulk(fd, req, buf, cap, opts);
}

#define lstat hook_lstat
#define open hook_open
#define openat hook_openat
#define fstatat hook_fstatat
#define getattrlistbulk hook_getattrlistbulk
#include "storage_mac.m"
#undef lstat
#undef open
#undef openat
#undef fstatat
#undef getattrlistbulk

static dispatch_semaphore_t wake;
uint64_t switchblade_desktop_live_host(uint64_t host) { return host; }
void switchblade_desktop_notify_host(uint64_t host, int32_t code) {
    assert(host == 1 && code == SWITCHBLADE_MENU_STORAGE_READY);
    dispatch_semaphore_signal(wake);
}

static NSString *wait_result(uint64_t seq) {
    static uint8_t bytes[512 * 1024];
    for (;;) {
        assert(!dispatch_semaphore_wait(wake, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
        uint64_t len = switchblade_mac_storage_read(1, bytes, sizeof(bytes));
        NSString *s = [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding];
        if ([s hasPrefix:[NSString stringWithFormat:@"%llu\tdone\t", seq]] ||
            [s hasPrefix:[NSString stringWithFormat:@"%llu\terror\t", seq]]) return s;
    }
}

int main(void) {
    @autoreleasepool {
        wake = dispatch_semaphore_create(0);
        NSFileManager *fm = NSFileManager.defaultManager;
        NSString *base = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSString *root = [base stringByAppendingPathComponent:@"root"];
        NSString *clean = [base stringByAppendingPathComponent:@"clean"];
        assert([fm createDirectoryAtPath:root withIntermediateDirectories:YES attributes:nil error:nil]);
        assert([fm createDirectoryAtPath:clean withIntermediateDirectories:YES attributes:nil error:nil]);
        assert([fm createDirectoryAtPath:[root stringByAppendingPathComponent:@"cloud_dir"] withIntermediateDirectories:YES attributes:nil error:nil]);
        assert([fm createDirectoryAtPath:[root stringByAppendingPathComponent:@"deadlk_open"] withIntermediateDirectories:YES attributes:nil error:nil]);
        NSString *deadlk_list = [root stringByAppendingPathComponent:@"deadlk_list"];
        assert([fm createDirectoryAtPath:deadlk_list withIntermediateDirectories:YES attributes:nil error:nil]);
        assert([fm createFileAtPath:[root stringByAppendingPathComponent:@"cloud_file"] contents:nil attributes:nil]);
        NSData *payload = [NSMutableData dataWithLength:4096];
        for (int i = 0; i < 8; i++) {
            NSString *sub = [root stringByAppendingPathComponent:[NSString stringWithFormat:@"sub%d", i]];
            assert([fm createDirectoryAtPath:sub withIntermediateDirectories:YES attributes:nil error:nil]);
            assert([payload writeToFile:[sub stringByAppendingPathComponent:@"data"] atomically:NO]);
        }
        assert([payload writeToFile:[clean stringByAppendingPathComponent:@"ok"] atomically:NO]);

        struct stat st;
        assert(lstat(root.fileSystemRepresentation, &st) == 0);
        hook_root_ino = st.st_ino;
        assert(lstat(deadlk_list.fileSystemRepresentation, &st) == 0);
        hook_deadlk_list_ino = st.st_ino;

        int proc_before = getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS);
        int orig_thread = getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD);
        assert(proc_before >= 0 && orig_thread >= 0);
        assert(setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD,
                              IOPOL_MATERIALIZE_DATALESS_FILES_ON) == 0);
        hook_main_thread = pthread_self();

        // 1. Dataless scan root exits before open(), reports 0:1:0 error, and restores thread policy.
        atomic_store(&hook_root_open_calls, 0);
        atomic_store(&hook_root_dataless, true);
        atomic_store(&hook_active, true);
        uint64_t seq = g2_tsv_slot_next_seq(&storage_slot);
        storage_walk(1, seq, root);
        NSString *res = wait_result(seq);
        assert([res containsString:@"\terror\t"] && [res hasSuffix:@"\t0:1:0\n"]);
        assert(atomic_load(&hook_root_open_calls) == 0);
        assert(getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD) ==
               IOPOL_MATERIALIZE_DATALESS_FILES_ON);
        assert(getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS) == proc_before);

        // 2. Mixed tree: SF_DATALESS folder skipped before openat(), EDEADLK on openat and
        //    getattrlistbulk both counted as unreadable, SF_DATALESS file kept at 0 bytes,
        //    and every scan thread (main and GCD helpers) runs with materialization OFF.
        atomic_store(&hook_root_dataless, false);
        atomic_store(&hook_force_plain_root, true);
        atomic_store(&hook_cloud_openat_calls, 0);
        atomic_store(&hook_policy_violations, 0);
        atomic_store(&hook_bulk_calls, 0);
        atomic_store(&hook_helper_calls, 0);
        seq = g2_tsv_slot_next_seq(&storage_slot);
        storage_walk(1, seq, root);
        res = wait_result(seq);
        NSString *header = [res componentsSeparatedByString:@"\n"].firstObject;
        assert([header containsString:@"\tdone\t"] && [header hasSuffix:@"\t0:3:0"]);
        assert(atomic_load(&hook_cloud_openat_calls) == 0);
        assert(atomic_load(&hook_policy_violations) == 0);
        assert(atomic_load(&hook_bulk_calls) > 1);
        assert(atomic_load(&hook_helper_calls) > 0);
        assert(![res containsString:@"\tcloud_dir\n"]);
        assert([res containsString:@"row\t0\t0\tcloud_file\n"]);
        assert([res containsString:@"\tsub0\n"]);
        assert(getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD) ==
               IOPOL_MATERIALIZE_DATALESS_FILES_ON);
        assert(getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS) == proc_before);

        // 3. Subsequent queued scan on switchblade.storage finishes cleanly after a dataless scan.
        const char *rp = root.fileSystemRepresentation;
        seq = switchblade_mac_storage_scan(1, (const uint8_t *)rp, strlen(rp));
        res = wait_result(seq);
        header = [res componentsSeparatedByString:@"\n"].firstObject;
        assert([header containsString:@"\tdone\t"] && [header hasSuffix:@"\t0:3:0"]);
        assert(atomic_load(&hook_policy_violations) == 0);

        atomic_store(&hook_active, false);
        const char *cp = clean.fileSystemRepresentation;
        seq = switchblade_mac_storage_scan(1, (const uint8_t *)cp, strlen(cp));
        res = wait_result(seq);
        assert([res containsString:@"\tdone\t"] && [res containsString:@"\tok\n"]);
        assert(getiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS) == proc_before);

        assert(setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, orig_thread) == 0);
        assert([fm removeItemAtPath:base error:nil]);
        puts("storage_dataless_mac_test: ok");
    }
}
