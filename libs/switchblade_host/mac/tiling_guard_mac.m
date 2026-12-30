// Windows of a hidden workspace wait in a corner of the display. If Orlok crashes or is killed they
// would stay there, so before it hides anything it writes down where every window came from, and a
// second, idle Orlok process waits for the first to end. If the list is still there by then, the
// helper puts the windows back and removes it.
#include "tiling_mac.h"
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/event.h>

extern AXError _AXUIElementGetWindow(AXUIElementRef element, CGWindowID *out) __attribute__((weak_import));
extern char **environ;

static AXError guard_put_back(AXUIElementRef win, CGRect r) {
    AXValueRef p = AXValueCreate(kAXValueCGPointType, &r.origin), s = AXValueCreate(kAXValueCGSizeType, &r.size);
    (void)AXUIElementSetAttributeValue(win, kAXPositionAttribute, p);
    (void)AXUIElementSetAttributeValue(win, kAXSizeAttribute, s);
    AXError e = AXUIElementSetAttributeValue(win, kAXPositionAttribute, p);
    CFRelease(p);
    CFRelease(s);
    return e;
}

// The list: a first line with the pid of the Orlok that wrote it, then `wid pid x y w h` per window.
uint64_t switchblade_mac_tiling_restore(const uint8_t *path, uint64_t len, uint64_t owner) {
    @autoreleasepool {
        NSString *file = g2_ns_from_utf8(path, len);
        NSString *text = file ? [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL] : nil;
        if (!text || !_AXUIElementGetWindow || !ax_allowed_everywhere()) return 0uLL;
        NSArray<NSString *> *lines = [text componentsSeparatedByString:@"\n"];
        if (owner != 0 && (uint64_t)lines.firstObject.longLongValue != owner) return 0uLL;
        NSMutableDictionary<NSNumber *, NSValue *> *home = [NSMutableDictionary dictionary];
        NSMutableOrderedSet<NSNumber *> *pids = [NSMutableOrderedSet orderedSet];
        for (NSUInteger i = 1; i < lines.count; i++) {
            NSArray<NSString *> *f = [lines[i] componentsSeparatedByString:@"\t"];
            if (f.count < 6 || f[4].doubleValue <= 0 || f[5].doubleValue <= 0) continue;
            home[@(f[0].intValue)] = [NSValue valueWithRect:NSMakeRect(f[2].doubleValue, f[3].doubleValue, f[4].doubleValue, f[5].doubleValue)];
            [pids addObject:@(f[1].intValue)];
        }
        __block _Atomic uint64_t moved = 0;
        // The helper has time to wait for an app that is too busy to answer. A starting Orlok hasn't.
        for (int round = 0; pids.count > 0 && round < (owner != 0 ? 15 : 1); round++) {
            if (round > 0) {
                sleep(1);
                // Another Orlok has started and taken over.
                NSString *now = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL];
                if (![now isEqualToString:text]) return atomic_load(&moved);
            }
            NSMutableOrderedSet<NSNumber *> *busy = [NSMutableOrderedSet orderedSet];
            dispatch_apply(pids.count, DISPATCH_APPLY_AUTO, ^(size_t i) {
                pid_t pid = pids[i].intValue;
                AXUIElementRef app = AXUIElementCreateApplication(pid);
                AXUIElementSetMessagingTimeout(app, 0.5f);
                CFTypeRef list = NULL;
                bool answers = AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &list) != kAXErrorCannotComplete;
                for (id el in (NSArray *)CFBridgingRelease(list)) {
                    CGWindowID wid = 0;
                    if (_AXUIElementGetWindow((__bridge AXUIElementRef)el, &wid) != kAXErrorSuccess || !home[@(wid)]) continue;
                    AXError e = guard_put_back((__bridge AXUIElementRef)el, NSRectToCGRect(home[@(wid)].rectValue));
                    if (e == kAXErrorSuccess) atomic_fetch_add(&moved, 1);
                    else if (e == kAXErrorCannotComplete) answers = false;
                }
                CFRelease(app);
                if (!answers && kill(pid, 0) == 0) @synchronized (busy) { [busy addObject:@(pid)]; }
            });
            pids = busy;
        }
        // An Orlok that started during the last round has its own list there by now, and still needs it.
        NSString *left = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL];
        if ([left isEqualToString:text]) (void)unlink(file.fileSystemRepresentation);
        return atomic_load(&moved);
    }
}

// The helper's whole life: wait for `pid` to end, then clean up after it.
uint64_t switchblade_mac_tiling_guard(uint64_t pid, const uint8_t *path, uint64_t len) {
    int kq = kqueue();
    struct kevent ev;
    EV_SET(&ev, (uintptr_t)pid, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, NULL);
    if (kq < 0) return 0uLL;
    // An error here means that it has already ended.
    if (kevent(kq, &ev, 1, NULL, 0, NULL) == 0) {
        while (kevent(kq, NULL, 0, &ev, 1, NULL) < 0 && errno == EINTR) {}
    }
    close(kq);
    return switchblade_mac_tiling_restore(path, len, pid);
}

void switchblade_tiling_guard_start(NSString *ledger) {
    static bool started;
    if (started || !ledger) return;
    char exe[PATH_MAX];
    uint32_t cap = sizeof exe;
    if (_NSGetExecutablePath(exe, &cap) != 0) return;
    char pid[16];
    snprintf(pid, sizeof pid, "%d", getpid());
    char *args[] = { exe, (char *)"tiling-guard", pid, (char *)ledger.fileSystemRepresentation, NULL };
    posix_spawnattr_t attr;
    if (posix_spawnattr_init(&attr) != 0) return;
    // Its own session, so that whatever ends Orlok's process group leaves it alone.
    (void)posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT);
    pid_t child = 0;
    started = posix_spawn(&child, exe, NULL, &attr, args, environ) == 0;
    (void)posix_spawnattr_destroy(&attr);
}
