// Eyes and hands of automatic tiling (libs/switchblade_host/mac/tiling_mac.m). It reports windows,
// displays and focus, and carries out moves; where a window belongs is decided in src/tiling.
// - Shared state lives on the main thread. Every app has its own serial queue for Accessibility
//   calls, so one app that doesn't answer holds up neither the others nor Orlok.
// - Changes arrive as notifications. Only the app that changed is read again, and reports go out
//   once the reads in flight are back, so a report never shows half of a change.
#include "desktop_internal.h"
#include "tiling_mac.h"
#include <signal.h>

extern AXError _AXUIElementGetWindow(AXUIElementRef element, CGWindowID *out) __attribute__((weak_import));

#ifndef kAXFullScreenAttribute
#define kAXFullScreenAttribute CFSTR("AXFullScreen")
#endif

// Keep in step with TILE_FLAG_* in src/tiling/tile_model.blood.
#define TILE_MINIMIZED  1u
#define TILE_FULLSCREEN 2u
#define TILE_AWAY       4u
#define TILE_APP_HIDDEN 8u
#define TILE_TILES      16u
#define TILE_STUCK      32u

#define TILE_MAX_BYTES      (128u * 1024u)
#define TILE_AX_TIMEOUT_S   0.25f
#define TILE_GATHER_MS      4    // wait for more changes before a report
#define TILE_GATHER_MAX_MS  60   // but never longer than this for a slow app
#define TILE_MOVE_MAX_MS    500  // a batch counts as done after this, with or without a slow app
#define TILE_MOUSE_POLL_MS  30
#define TILE_START_MAX_MS   1500 // the first report waits this long for every app
#define TILE_MENU_CLICK_S   1.0  // an app that comes forward this soon after a click came because of it
#define TILE_MENU_BAR_H     24.0 // at least this high, also where it hides by itself
#define TILE_MENU_POLL_MS   100
#define TILE_MENU_COMES_MS  2500 // a click on the menu bar opens a menu within this time, or it opens none
#define TILE_MENU_GONE_MS   600

static char      g_tile_buf[TILE_MAX_BYTES];
static G2TsvSlot g_tile_slot = G2_TSV_SLOT_INIT(g_tile_buf, true);

typedef struct { uint32_t wid; uint32_t flags; CGRect frame; } TileRow;

@interface SBTileWin : NSObject {
@public
    uint32_t wid;
    uint32_t flags;
    bool     tiles;
    bool     ignored; // panels, menus and picture-in-picture players live above the normal layer
    bool     seen;
    CGRect   frame;
    id       el;
}
@end
@implementation SBTileWin
@end

@interface SBTileApp : NSObject {
@public
    pid_t            pid;
    dispatch_queue_t q;
    NSString        *bundle;
    NSString        *name;
    // Main thread.
    NSData          *rows;
    uint32_t         focus;
    bool             hidden;
    bool             reading;
    bool             again;
    bool             moving;
    bool             watched; // its notifications are on
    // Queue `q`.
    id               el;
    AXObserverRef    obs;
    NSMutableDictionary<NSNumber *, SBTileWin *> *wins;
    uint32_t         q_focus;
    uint32_t         tries;
    NSData          *owed;   // moves that the app was too busy to answer
    uint32_t         owed_no;
    _Atomic bool     late;
}
@end
@implementation SBTileApp
- (void)dealloc {
    if (obs) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(), AXObserverGetRunLoopSource(obs), kCFRunLoopCommonModes);
        CFRelease(obs);
    }
}
@end

// Main thread.
static NSMutableDictionary<NSNumber *, SBTileApp *> *g_apps;
static NSMutableArray *g_tokens;
static uint64_t g_host, g_life, g_ack;
static pid_t    g_front;
static pid_t    g_bar_pid;  // the app whose menus the menu bar shows
static uint64_t g_menu_at;  // when one of its menus was last seen open, 0 while it isn't about menus
static bool     g_menu_seen;
static int      g_reading;
static bool     g_gathering, g_first, g_mouse_polling;
static uint64_t g_look;
static uint64_t g_gather_since, g_started;
static uint32_t g_dragged, g_dropped;
static pid_t    g_dragged_pid;
static NSString *g_last;
static dispatch_group_t g_writes;
static NSString *g_ledger;
static _Atomic uint64_t g_era; // counts the starts, for work that outlives a stop
static _Atomic int g_late;     // apps that still owe a move

static uint64_t tile_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / NSEC_PER_MSEC; }
static bool tile_mouse_down(void) { return CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft); }
static AXUIElementRef tile_el(id el) { return (__bridge AXUIElementRef)el; }

static void tile_on_main_after(int ms, void (^work)(void)) {
    uint64_t life = g_life;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)ms * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (life == g_life && g_apps) work();
    });
}

// ---- Reading one app, on its queue ----

static bool tile_true(id v) { return [v isKindOfClass:NSNumber.class] && [v boolValue]; }

static id tile_copy(AXUIElementRef el, CFStringRef attr, AXError *err) {
    CFTypeRef v = NULL;
    AXError e = AXUIElementCopyAttributeValue(el, attr, &v);
    if (err) *err = e;
    return e == kAXErrorSuccess ? CFBridgingRelease(v) : nil;
}

static bool tile_value(id v, AXValueType type, void *out) {
    CFTypeRef ref = (__bridge CFTypeRef)v;
    return ref && CFGetTypeID(ref) == AXValueGetTypeID() && AXValueGetValue((AXValueRef)ref, type, out);
}

static bool tile_on_normal_layer(uint32_t wid) {
    const void *ids[] = { (const void *)(uintptr_t)wid };
    CFArrayRef arr = CFArrayCreate(NULL, ids, 1, NULL);
    NSArray *info = CFBridgingRelease(CGWindowListCreateDescriptionFromArray(arr));
    CFRelease(arr);
    NSNumber *layer = [info.firstObject objectForKey:(__bridge id)kCGWindowLayer];
    return !layer || layer.intValue == 0;
}

// Windows an app means to be resized freely are tiled; dialogs, palettes and fixed-size windows float.
// The full-screen button tells them apart; a window without any title bar buttons can't have one.
static bool tile_wants_tiling(AXUIElementRef el, id subrole, id modal, id full, id close) {
    if (![subrole isEqual:(__bridge id)kAXStandardWindowSubrole] || tile_true(modal)) return false;
    Boolean sizable = false;
    if (AXUIElementIsAttributeSettable(el, kAXSizeAttribute, &sizable) != kAXErrorSuccess || !sizable) return false;
    if (!full || CFGetTypeID((__bridge CFTypeRef)full) != AXUIElementGetTypeID()) {
        return !close || CFGetTypeID((__bridge CFTypeRef)close) != AXUIElementGetTypeID();
    }
    return tile_true(tile_copy(tile_el(full), kAXEnabledAttribute, NULL));
}

static AXError tile_read_win(SBTileApp *a, id el, SBTileWin *w) {
    static NSArray *attrs;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        attrs = @[ (__bridge id)kAXPositionAttribute, (__bridge id)kAXSizeAttribute, (__bridge id)kAXMinimizedAttribute,
                   (__bridge id)kAXFullScreenAttribute, (__bridge id)kAXRoleAttribute, (__bridge id)kAXSubroleAttribute,
                   (__bridge id)kAXModalAttribute, (__bridge id)kAXFullScreenButtonAttribute, (__bridge id)kAXCloseButtonAttribute ];
    });
    CFArrayRef raw = NULL;
    AXError err = AXUIElementCopyMultipleAttributeValues(tile_el(el), (__bridge CFArrayRef)attrs, 0, &raw);
    NSArray *v = CFBridgingRelease(raw);
    if (err != kAXErrorSuccess || v.count != attrs.count) return err == kAXErrorSuccess ? kAXErrorFailure : err;
    CGPoint p; CGSize s;
    if (!tile_value(v[0], kAXValueCGPointType, &p) || !tile_value(v[1], kAXValueCGSizeType, &s)) return kAXErrorFailure;
    if (![v[4] isEqual:(__bridge id)kAXWindowRole]) return kAXErrorFailure;
    if (!w->el) {
        w->el = el;
        AXUIElementSetMessagingTimeout(tile_el(el), TILE_AX_TIMEOUT_S);
        w->ignored = !tile_on_normal_layer(w->wid);
        if (a->obs) (void)AXObserverAddNotification(a->obs, tile_el(el), kAXUIElementDestroyedNotification, (void *)(intptr_t)a->pid);
    }
    // Asked again while the answer is no: a dialog over a window switches its buttons off.
    if (!w->ignored && !w->tiles) w->tiles = tile_wants_tiling(tile_el(el), v[5], v[6], v[7], v[8]);
    w->frame = CGRectMake(p.x, p.y, s.width, s.height);
    w->flags = (w->tiles ? TILE_TILES : 0u) | (tile_true(v[2]) ? TILE_MINIMIZED : 0u) | (tile_true(v[3]) ? TILE_FULLSCREEN : 0u);
    return kAXErrorSuccess;
}

static AXError tile_get_wid(id el, uint32_t *wid) {
    *wid = 0;
    if (!el || CFGetTypeID((__bridge CFTypeRef)el) != AXUIElementGetTypeID()) return kAXErrorFailure;
    return _AXUIElementGetWindow(tile_el(el), wid);
}
static uint32_t tile_wid(id el) {
    uint32_t wid = 0;
    return tile_get_wid(el, &wid) == kAXErrorSuccess ? wid : 0;
}

// False when the app didn't answer; what was known about its windows then stays, marked as stuck.
static bool tile_scan(SBTileApp *a) {
    AXError err = kAXErrorSuccess;
    NSArray *list = tile_copy(tile_el(a->el), kAXWindowsAttribute, &err);
    if (err != kAXErrorSuccess && err != kAXErrorNoValue && err != kAXErrorAttributeUnsupported && kill(a->pid, 0) == 0) {
        for (SBTileWin *w in a->wins.allValues) w->flags |= TILE_STUCK;
        return false;
    }
    for (SBTileWin *w in a->wins.allValues) w->seen = false;
    bool all = true; // every window answered
    for (id el in list) {
        uint32_t wid = 0;
        if (tile_get_wid(el, &wid) == kAXErrorCannotComplete) all = false;
        if (!wid) continue;
        SBTileWin *w = a->wins[@(wid)];
        if (!w) {
            w = [[SBTileWin alloc] init];
            w->wid = wid;
        }
        err = tile_read_win(a, el, w);
        if (err == kAXErrorSuccess) a->wins[@(wid)] = w;
        else if (err == kAXErrorCannotComplete) all = false;
        w->seen = true;
    }
    // Accessibility leaves out windows on other macOS Spaces and tabs behind the front one. Those
    // still answer; a closed window doesn't.
    for (SBTileWin *w in a->wins.allValues) {
        if (w->seen) continue;
        AXError gone = kAXErrorSuccess;
        (void)tile_copy(tile_el(w->el), kAXRoleAttribute, &gone);
        if (gone == kAXErrorCannotComplete || (gone == kAXErrorSuccess && !all)) {
            w->flags |= TILE_STUCK; // perhaps in the list, as the one that didn't answer
            all = false;
        } else if (gone == kAXErrorSuccess) w->flags |= TILE_AWAY;
        else [a->wins removeObjectForKey:@(w->wid)];
    }
    a->q_focus = tile_wid(tile_copy(tile_el(a->el), kAXFocusedWindowAttribute, NULL));
    return all || kill(a->pid, 0) != 0;
}

static NSData *tile_rows(SBTileApp *a) {
    NSMutableData *out = [NSMutableData data];
    for (SBTileWin *w in a->wins.allValues) {
        if (w->ignored) continue;
        TileRow r = { .wid = w->wid, .flags = w->flags | (a->owed ? TILE_STUCK : 0u), .frame = w->frame };
        [out appendBytes:&r length:sizeof r];
    }
    return out;
}

// ---- Reports, on the main thread ----

static void tile_touch(SBTileApp *a);
static void tile_gather(void);
static void tile_wait_for_mouse_up(void);

// Front to back, so that the window in use comes first when tiling starts.
static NSArray<NSNumber *> *tile_front_to_back(void) {
    NSMutableArray *out = [NSMutableArray array];
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary *w in all) [out addObject:w[(__bridge id)kCGWindowNumber] ?: @0];
    return out;
}

static NSString *tile_display_id(NSScreen *s) {
    CGDirectDisplayID did = [s.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    CFUUIDRef uuid = CGDisplayCreateUUIDFromDisplayID(did);
    if (!uuid) return [NSString stringWithFormat:@"%u", did];
    NSString *str = CFBridgingRelease(CFUUIDCreateString(NULL, uuid));
    CFRelease(uuid);
    return str;
}

static NSString *tile_rect_text(CGRect r) {
    return [NSString stringWithFormat:@"%.1f\t%.1f\t%.1f\t%.1f", r.origin.x, r.origin.y, r.size.width, r.size.height];
}

static void tile_publish(void) {
    NSMutableString *out = [NSMutableString stringWithCapacity:4096];
    SBTileApp *front = g_apps[@(g_front)];
    uint32_t focus = front && !front->hidden ? front->focus : 0;
    // Nothing moves while the button is down, so its release has to be reported too.
    bool down = tile_mouse_down();
    if (down) tile_wait_for_mouse_up();
    [out appendFormat:@"TILING_V1\t%llu\t%d\t%u\t%u\t%d\t%d\n", g_ack, down ? 1 : 0, g_dropped, focus, front ? 1 : 0, g_menu_at ? 1 : 0];
    CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
    for (NSScreen *s in NSScreen.screens) {
        NSRect f = s.frame, v = s.visibleFrame;
        [out appendFormat:@"DSP\t%@\t%@\t%@\n", tile_display_id(s),
            tile_rect_text(CGRectMake(f.origin.x, top - NSMaxY(f), f.size.width, f.size.height)),
            tile_rect_text(CGRectMake(v.origin.x, top - NSMaxY(v), v.size.width, v.size.height))];
    }
    NSMutableArray<NSArray *> *rows = [NSMutableArray array];
    NSArray<NSNumber *> *order = g_first ? tile_front_to_back() : nil;
    for (NSNumber *key in [g_apps.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        SBTileApp *a = g_apps[key];
        const TileRow *r = a->rows.bytes;
        for (NSUInteger i = 0; i < a->rows.length / sizeof(TileRow); i++) {
            NSString *line = [NSString stringWithFormat:@"WIN\t%u\t%d\t%u\t%@\t%@\t%@\n", r[i].wid, a->pid,
                r[i].flags | (a->hidden ? TILE_APP_HIDDEN : 0u), tile_rect_text(r[i].frame), a->bundle, a->name];
            NSUInteger at = order ? [order indexOfObject:@(r[i].wid)] : r[i].wid;
            [rows addObject:@[ @(at), line ]];
        }
    }
    [rows sortUsingComparator:^NSComparisonResult(NSArray *x, NSArray *y) { return [x[0] compare:y[0]]; }];
    for (NSArray *row in rows) [out appendString:row[1]];
    g_dropped = 0;
    g_first = false;
    switchblade_tiling_border_raise();
    if ([out isEqualToString:g_last]) return;
    g_last = [out copy];
    (void)g2_tsv_slot_store(&g_tile_slot, g2_tsv_slot_next_seq(&g_tile_slot), out);
    SwitchbladeDesktop *d = desktop_for(g_host);
    if (d) desktop_post_menu(d, SWITCHBLADE_MENU_TILING_CHANGED, 0);
}

static void tile_gather_done(void) {
    uint64_t now = tile_ms();
    uint64_t limit = g_first ? g_started + TILE_START_MAX_MS : g_gather_since + TILE_GATHER_MAX_MS;
    if (g_reading > 0 && now < limit) {
        tile_on_main_after(TILE_GATHER_MS, ^{ tile_gather_done(); });
        return;
    }
    g_gathering = false;
    tile_publish();
}

static void tile_gather(void) {
    if (g_gathering) return;
    g_gathering = true;
    g_gather_since = tile_ms();
    tile_on_main_after(TILE_GATHER_MS, ^{ tile_gather_done(); });
}

// Queue `a->q`: read, then hand the result to the main thread. `then` runs there afterwards.
static void tile_scan_and_return(SBTileApp *a, uint64_t life, void (^then)(bool ok)) {
    bool ok = tile_scan(a);
    NSData *rows = tile_rows(a);
    uint32_t focus = a->q_focus;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (life != g_life || !g_apps) return;
        a->rows = rows;
        a->focus = focus;
        then(ok);
        tile_gather();
    });
}

static void tile_touch(SBTileApp *a) {
    if (!a) return;
    if (a->reading) {
        a->again = true;
        return;
    }
    a->reading = true;
    g_reading++;
    uint64_t life = g_life;
    dispatch_async(a->q, ^{
        @autoreleasepool {
            tile_scan_and_return(a, life, ^(bool ok) {
                if (!a->reading) return; // it ended meanwhile
                a->reading = false;
                g_reading--;
                if (a->again) {
                    a->again = false;
                    tile_touch(a);
                } else if (!ok && a->tries < 20) {
                    // Still starting, or busy: look again, less and less often.
                    a->tries++;
                    tile_on_main_after(100 << MIN(a->tries, 5u), ^{ if (g_apps[@(a->pid)] == a) tile_touch(a); });
                } else if (ok) {
                    a->tries = 0;
                }
            });
        }
    });
    tile_gather();
}

static void tile_touch_all(void) { for (SBTileApp *a in g_apps.allValues) tile_touch(a); }

// ---- What changed ----

static void tile_wait_for_mouse_up(void) {
    if (g_mouse_polling) return;
    g_mouse_polling = true;
    tile_on_main_after(TILE_MOUSE_POLL_MS, ^{
        g_mouse_polling = false;
        if (tile_mouse_down()) {
            tile_wait_for_mouse_up();
            return;
        }
        if (g_dragged) {
            g_dropped = g_dragged;
            g_dragged = 0;
            switchblade_tiling_border_hold(false);
            tile_touch(g_apps[@(g_dragged_pid)]);
        }
        g_last = nil;
        tile_gather();
    });
}

// An app can report the end of a drag after the button is already up.
static bool tile_just_dragged(void) {
    return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGEventLeftMouseUp) < 0.3
        && CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGEventLeftMouseDragged) < 0.4;
}

static void tile_ax_changed(AXObserverRef obs, AXUIElementRef el, CFStringRef what, void *ctx) {
    (void)obs;
    SBTileApp *a = g_apps[@((pid_t)(intptr_t)ctx)];
    if (!a) return;
    bool moved = CFEqual(what, kAXWindowMovedNotification) || CFEqual(what, kAXWindowResizedNotification);
    if (moved && a->moving) return; // our own work; it ends with a read
    if (moved && (tile_mouse_down() || tile_just_dragged())) {
        // The user drags: say nothing until the button is up, then report where the window ended.
        if (!g_dragged) g_dragged = tile_wid((__bridge id)el);
        switchblade_tiling_border_hold(g_dragged != 0);
        g_dragged_pid = a->pid;
        tile_wait_for_mouse_up();
        return;
    }
    tile_touch(a);
}

// Queue `a->q`.
static bool tile_observe(SBTileApp *a) {
    if (!a->obs) {
        if (AXObserverCreate(a->pid, tile_ax_changed, &a->obs) != kAXErrorSuccess) return false;
        CFRunLoopAddSource(CFRunLoopGetMain(), AXObserverGetRunLoopSource(a->obs), kCFRunLoopCommonModes);
    }
    const CFStringRef names[] = { kAXWindowCreatedNotification, kAXFocusedWindowChangedNotification, kAXMainWindowChangedNotification,
        kAXWindowMovedNotification, kAXWindowResizedNotification, kAXWindowMiniaturizedNotification, kAXWindowDeminiaturizedNotification };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        AXError e = AXObserverAddNotification(a->obs, tile_el(a->el), names[i], (void *)(intptr_t)a->pid);
        // An app that is still starting refuses in several ways.
        if (e != kAXErrorSuccess && e != kAXErrorNotificationAlreadyRegistered && e != kAXErrorNotificationUnsupported) return false;
    }
    return true;
}

static void tile_observe_soon(SBTileApp *a, int tries) {
    uint64_t life = g_life;
    dispatch_async(a->q, ^{
        bool ok = tile_observe(a);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (life != g_life || g_apps[@(a->pid)] != a) return;
            if (!ok && tries < 8) tile_on_main_after(100 << MIN(tries, 5), ^{ if (g_apps[@(a->pid)] == a) tile_observe_soon(a, tries + 1); });
            a->watched = ok;
            if (ok) tile_touch(a);
        });
    });
}

static SBTileApp *tile_add_app(NSRunningApplication *app) {
    pid_t pid = app.processIdentifier;
    if (pid <= 0 || pid == getpid() || app.terminated || app.activationPolicy != NSApplicationActivationPolicyRegular) return nil;
    SBTileApp *a = g_apps[@(pid)];
    if (a) return a;
    a = [[SBTileApp alloc] init];
    a->pid = pid;
    a->q = g2_serial_queue("orlok.tiling.app", QOS_CLASS_USER_INTERACTIVE);
    a->bundle = g2_tsv_escape(app.bundleIdentifier ?: @"");
    a->name = g2_tsv_escape(app.localizedName ?: @"");
    a->hidden = app.hidden;
    a->wins = [NSMutableDictionary dictionary];
    a->el = CFBridgingRelease(AXUIElementCreateApplication(pid));
    AXUIElementSetMessagingTimeout(tile_el(a->el), TILE_AX_TIMEOUT_S);
    g_apps[@(pid)] = a;
    tile_observe_soon(a, 0);
    tile_touch(a);
    return a;
}

// macOS drops a notification now and then, and a slow app can come up long after it was asked. So a
// moment after something happened, compare with what is on screen, and look again while it differs.
static void tile_look(uint64_t look, int again) {
    if (!g_apps || look != g_look) return; // ended, or a newer look is on its way
    bool differs = false;
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (!g_apps[@(app.processIdentifier)] && tile_add_app(app)) differs = true;
    }
    NSMutableSet<NSNumber *> *known = [NSMutableSet set], *stale = [NSMutableSet set];
    for (SBTileApp *a in g_apps.allValues) {
        const TileRow *row = a->rows.bytes;
        for (NSUInteger i = 0; i < a->rows.length / sizeof *row; i++) {
            if (!(row[i].flags & TILE_AWAY)) [known addObject:@(row[i].wid)];
        }
        if (!a->watched) [stale addObject:@(a->pid)];
    }
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    for (NSDictionary *w in all) {
        NSNumber *pid = w[(__bridge id)kCGWindowOwnerPID], *wid = w[(__bridge id)kCGWindowNumber];
        if ([w[(__bridge id)kCGWindowLayer] intValue] == 0 && pid && g_apps[pid] && wid && ![known containsObject:wid]) [stale addObject:pid];
    }
    for (NSNumber *pid in stale) {
        if (!g_apps[pid]->watched) tile_observe_soon(g_apps[pid], 8);
        tile_touch(g_apps[pid]);
    }
    if ((differs || stale.count > 0) && again < 8) tile_on_main_after(1000 << MIN(again, 4), ^{ tile_look(look, again + 1); });
}

static void tile_look_soon(void) {
    uint64_t look = ++g_look;
    tile_on_main_after(1000, ^{ tile_look(look, 0); });
}

// On an empty workspace Orlok is in front, and the menu bar still shows the last app's menus. A click
// on one brings that app forward, although the user asked for no window of it.
static bool tile_opens_menu(pid_t now) {
    if (g_front != getpid() || now != g_bar_pid) return false;
    if (CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGEventLeftMouseDown) > TILE_MENU_CLICK_S) return false;
    NSPoint p = NSEvent.mouseLocation;
    for (NSScreen *s in NSScreen.screens) {
        if (NSMouseInRect(p, s.frame, NO)) return p.y >= MIN(NSMaxY(s.visibleFrame), NSMaxY(s.frame) - TILE_MENU_BAR_H);
    }
    return false;
}

static bool tile_menu_open(pid_t pid) {
    NSArray *all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
    for (NSDictionary *w in all) {
        if ([w[(__bridge id)kCGWindowOwnerPID] intValue] == pid && [w[(__bridge id)kCGWindowLayer] intValue] == NSPopUpMenuWindowLevel) return true;
    }
    return false;
}

// Until the menu has been closed for a moment: what was picked in it may still open a window.
static void tile_follow_menu(uint64_t life, pid_t pid) {
    if (!g_apps || life != g_life || !g_menu_at) return;
    uint64_t now = tile_ms();
    if (g_front == pid) {
        // A held button isn't a menu yet: a slow app opens its menu well after the click.
        bool open = tile_menu_open(pid);
        if (open) g_menu_seen = true;
        if (open || tile_mouse_down()) g_menu_at = now;
    }
    if (g_front != pid || now - g_menu_at > (g_menu_seen ? TILE_MENU_GONE_MS : TILE_MENU_COMES_MS)) {
        g_menu_at = 0;
        tile_gather();
        return;
    }
    tile_on_main_after(TILE_MENU_POLL_MS, ^{ tile_follow_menu(life, pid); });
}

static void tile_on(NSNotificationCenter *nc, NSNotificationName name, void (^work)(NSRunningApplication *app)) {
    id token = [nc addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
        if (g_apps) work(note.userInfo[NSWorkspaceApplicationKey]);
    }];
    [g_tokens addObject:@[ nc, token ]];
}

static void tile_watch(void) {
    NSNotificationCenter *ws = NSWorkspace.sharedWorkspace.notificationCenter;
    tile_on(ws, NSWorkspaceDidLaunchApplicationNotification, ^(NSRunningApplication *app) {
        (void)tile_add_app(app);
        tile_look_soon();
    });
    tile_on(ws, NSWorkspaceDidActivateApplicationNotification, ^(NSRunningApplication *app) {
        // The app that had the focus may have lost its window: read both before saying anything.
        tile_touch(g_apps[@(g_front)]);
        pid_t pid = app.processIdentifier;
        bool menu = tile_opens_menu(pid);
        g_front = pid;
        if (app.activationPolicy == NSApplicationActivationPolicyRegular) g_bar_pid = pid;
        g_menu_at = menu ? tile_ms() : 0;
        g_menu_seen = false;
        if (menu) tile_follow_menu(g_life, pid);
        tile_touch(tile_add_app(app));
        tile_gather();
        tile_look_soon();
    });
    tile_on(ws, NSWorkspaceDidTerminateApplicationNotification, ^(NSRunningApplication *app) {
        SBTileApp *a = g_apps[@(app.processIdentifier)];
        if (!a) return;
        if (a->reading) g_reading--;
        a->reading = false;
        [g_apps removeObjectForKey:@(app.processIdentifier)];
        a->again = false;
        tile_gather();
    });
    void (^hidden)(NSRunningApplication *) = ^(NSRunningApplication *app) {
        SBTileApp *a = g_apps[@(app.processIdentifier)];
        if (a) a->hidden = app.hidden;
        tile_touch(a);
    };
    tile_on(ws, NSWorkspaceDidHideApplicationNotification, hidden);
    tile_on(ws, NSWorkspaceDidUnhideApplicationNotification, hidden);
    tile_on(ws, NSWorkspaceActiveSpaceDidChangeNotification, ^(NSRunningApplication *app) { (void)app; tile_touch_all(); });
    tile_on(ws, NSWorkspaceDidWakeNotification, ^(NSRunningApplication *app) { (void)app; tile_touch_all(); });
    tile_on(NSNotificationCenter.defaultCenter, NSApplicationDidChangeScreenParametersNotification, ^(NSRunningApplication *app) {
        (void)app;
        tile_on_main_after(150, ^{ tile_touch_all(); });
    });
}

// ---- Moves, on the app's queue ----

typedef struct { char kind; uint32_t wid; CGRect rect; } TileOp; // kind: P place, H hide, F focus, R raise

static bool tile_set(AXUIElementRef el, CFStringRef attr, AXValueType type, const void *value) {
    AXValueRef v = AXValueCreate(type, value);
    AXError e = AXUIElementSetAttributeValue(el, attr, v);
    CFRelease(v);
    return e != kAXErrorCannotComplete;
}

static bool tile_write(AXUIElementRef el, CGRect to, CGRect now, bool only_move) {
    bool same = fabs(to.size.width - now.size.width) < 1.0 && fabs(to.size.height - now.size.height) < 1.0;
    // Size before and after the move: macOS cuts a size that doesn't fit where the window is now.
    if (!only_move && !same && !tile_set(el, kAXSizeAttribute, kAXValueCGSizeType, &to.size)) return false;
    if (!tile_set(el, kAXPositionAttribute, kAXValueCGPointType, &to.origin)) return false;
    return only_move || same || tile_set(el, kAXSizeAttribute, kAXValueCGSizeType, &to.size);
}

static void tile_focus_win(SBTileApp *a, SBTileWin *w) {
    (void)AXUIElementSetAttributeValue(tile_el(w->el), kAXMainAttribute, kCFBooleanTrue);
    (void)AXUIElementPerformAction(tile_el(w->el), kAXRaiseAction);
    if (AXUIElementSetAttributeValue(tile_el(a->el), kAXFrontmostAttribute, kCFBooleanTrue) != kAXErrorSuccess) {
        [[NSRunningApplication runningApplicationWithProcessIdentifier:a->pid] activateWithOptions:0];
    }
}

// Queue `a->q`. Carries out `ops`, after what the app still owed. False when it is too busy to answer.
static bool tile_run_ops(SBTileApp *a, NSData *ops) {
    const TileOp *op = ops.bytes, *old = a->owed.bytes;
    NSUInteger n = ops.length / sizeof *op;
    NSMutableData *all = [NSMutableData data], *owed = [NSMutableData data];
    for (NSUInteger i = 0; i < a->owed.length / sizeof *old; i++) {
        bool newer = false;
        for (NSUInteger k = 0; k < n; k++) newer = newer || op[k].wid == old[i].wid;
        if (!newer) [all appendBytes:&old[i] length:sizeof *old];
    }
    [all appendData:ops];
    // With this on, an app animates or drops frame changes; screen readers get it back right after.
    CFStringRef eui = CFSTR("AXEnhancedUserInterface");
    bool animated = tile_true(tile_copy(tile_el(a->el), eui, NULL));
    if (animated) (void)AXUIElementSetAttributeValue(tile_el(a->el), eui, kCFBooleanFalse);
    op = all.bytes;
    for (NSUInteger i = 0; i < all.length / sizeof *op; i++) {
        SBTileWin *w = a->wins[@(op[i].wid)];
        if (!w) continue;
        if (op[i].kind == 'F') tile_focus_win(a, w);
        else if (op[i].kind == 'R') (void)AXUIElementPerformAction(tile_el(w->el), kAXRaiseAction);
        // After one move without an answer, don't wait again for the others.
        else if (owed.length > 0 || !tile_write(tile_el(w->el), op[i].rect, w->frame, op[i].kind == 'H')) [owed appendBytes:&op[i] length:sizeof *op];
    }
    if (animated) (void)AXUIElementSetAttributeValue(tile_el(a->el), eui, kCFBooleanTrue);
    bool late = owed.length > 0 && kill(a->pid, 0) == 0;
    a->owed = late ? owed : nil;
    a->owed_no++;
    if (atomic_exchange(&a->late, late) != late) atomic_fetch_add(&g_late, late ? 1 : -1);
    return !late;
}

// Queue `a->q`. An app that starts or works hard gets its moves again, less and less often. That goes
// on after tiling was turned off, so that its windows come back too.
static void tile_run_owed_soon(SBTileApp *a, int again, uint64_t era) {
    uint32_t no = a->owed_no;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(100 << MIN(again, 5)) * (int64_t)NSEC_PER_MSEC), a->q, ^{
        @autoreleasepool {
            if (era != atomic_load(&g_era) || no != a->owed_no) return; // newer moves took over
            if (!tile_run_ops(a, [NSData data])) {
                if (again < 14) tile_run_owed_soon(a, again + 1, era);
                return;
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (g_apps) tile_touch(g_apps[@(a->pid)]);
                else if (era == atomic_load(&g_era) && atomic_load(&g_late) == 0) (void)unlink(g_ledger.fileSystemRepresentation);
            });
        }
    });
}

// An empty workspace: Orlok itself takes the focus without a window, so that typing doesn't reach
// a hidden one.
static void tile_focus_nothing(void) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        AXUIElementRef me = AXUIElementCreateApplication(getpid());
        AXUIElementSetMessagingTimeout(me, TILE_AX_TIMEOUT_S);
        (void)AXUIElementSetAttributeValue(me, kAXFrontmostAttribute, kCFBooleanTrue);
        CFRelease(me);
        dispatch_async(dispatch_get_main_queue(), ^{ if (!NSApp.active) [NSApp activateIgnoringOtherApps:YES]; });
    });
}

static void tile_batch_done(uint64_t seq) {
    if (g_ack >= seq) return;
    g_ack = seq;
    tile_gather();
    tile_look_soon();
}

// Lines of `P|H|F|R wid pid x y w h`, tab separated, after a first line with the batch's number.
uint64_t switchblade_mac_tiling_apply(uint64_t host, const uint8_t *bytes, uint64_t len) {
    if (!g_apps || host != g_host) return 0uLL;
    @autoreleasepool {
        NSArray<NSString *> *lines = [g2_ns_from_utf8(bytes, len) componentsSeparatedByString:@"\n"];
        uint64_t seq = strtoull(lines.firstObject.UTF8String ?: "0", NULL, 10);
        NSMutableDictionary<NSNumber *, NSMutableData *> *by_app = [NSMutableDictionary dictionary];
        NSNumber *focus = nil;
        for (NSUInteger i = 1; i < lines.count; i++) {
            NSArray<NSString *> *f = [lines[i] componentsSeparatedByString:@"\t"];
            if (f.count < 7) continue;
            TileOp op = { .kind = (char)[f[0] characterAtIndex:0], .wid = (uint32_t)f[1].longLongValue,
                .rect = CGRectMake(f[3].doubleValue, f[4].doubleValue, f[5].doubleValue, f[6].doubleValue) };
            NSNumber *pid = @(f[2].intValue);
            if (op.kind == 'F') focus = pid;
            if (!g_apps[pid]) continue;
            if (!by_app[pid]) by_app[pid] = [NSMutableData data];
            [by_app[pid] appendBytes:&op length:sizeof op];
        }
        if (focus && focus.intValue == 0) tile_focus_nothing();
        __block NSUInteger left = by_app.count;
        uint64_t life = g_life, era = atomic_load(&g_era);
        for (NSNumber *pid in by_app) {
            SBTileApp *a = g_apps[pid];
            NSData *ops = by_app[pid];
            a->moving = true;
            dispatch_group_async(g_writes, a->q, ^{
                @autoreleasepool {
                    if (!tile_run_ops(a, ops)) tile_run_owed_soon(a, 0, era);
                    tile_scan_and_return(a, life, ^(bool ok) {
                        (void)ok;
                        a->moving = false;
                        if (--left == 0) tile_batch_done(seq);
                    });
                }
            });
        }
        if (left == 0) tile_batch_done(seq);
        else tile_on_main_after(TILE_MOVE_MAX_MS, ^{ tile_batch_done(seq); });
        return 1uLL;
    }
}

uint64_t switchblade_mac_tiling_start(uint64_t host, const uint8_t *ledger, uint64_t len) {
    SwitchbladeDesktop *d = desktop_for(host);
    if (!d || d->headless || !_AXUIElementGetWindow || !ax_allowed_everywhere()) return 0uLL;
    if (g_apps) return (uint64_t)getpid();
    @autoreleasepool {
        g_ledger = g2_ns_from_utf8(ledger, len);
        switchblade_tiling_guard_start(g_ledger);
        atomic_fetch_add(&g_era, 1);
        atomic_store(&g_late, 0);
        g_host = host;
        g_life++;
        g_ack = 0;
        g_reading = 0;
        g_gathering = g_mouse_polling = false;
        g_dragged = g_dropped = 0;
        g_first = true;
        g_last = nil;
        g_started = tile_ms();
        g_apps = [NSMutableDictionary dictionary];
        g_tokens = [NSMutableArray array];
        g_writes = dispatch_group_create();
        g_front = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
        g_bar_pid = NSWorkspace.sharedWorkspace.menuBarOwningApplication.processIdentifier;
        g_menu_at = 0;
        tile_watch();
        for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) (void)tile_add_app(app);
        tile_gather();
        tile_look_soon();
        return (uint64_t)getpid();
    }
}

// Ends tiling after the moves already asked for, waiting at most `wait_ms` for them. 1 when they are done.
uint64_t switchblade_mac_tiling_stop(uint64_t host, uint64_t wait_ms) {
    if (!g_apps || host != g_host) return 1uLL;
    for (NSArray *t in g_tokens) [(NSNotificationCenter *)t[0] removeObserver:t[1]];
    g_tokens = nil;
    g_life++;
    g_apps = nil;
    switchblade_tiling_border_hold(false);
    switchblade_tiling_border_hide();
    long late = dispatch_group_wait(g_writes, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait_ms * NSEC_PER_MSEC)));
    return late == 0 && atomic_load(&g_late) == 0 ? 1uLL : 0uLL;
}

uint64_t switchblade_mac_tiling_read(uint64_t host, uint8_t *buf, uint64_t cap) {
    (void)host;
    return g2_tsv_slot_read(&g_tile_slot, buf, cap, true);
}
