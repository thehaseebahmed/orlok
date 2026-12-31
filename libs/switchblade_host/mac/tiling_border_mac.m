// The border around the window with the focus while tiling is on: one window of Orlok's that lets
// every click through, just above the window it belongs to. Main thread only.
#include "tiling_mac.h"

static NSPanel *g_border;
static uint32_t g_border_wid; // the window it is around, 0 while it is hidden
static bool g_border_held;

// macOS doesn't say how round another app's window is. These are its standard windows.
static CGFloat border_window_radius(void) {
    if (@available(macOS 26.0, *)) return 16.0;
    return 10.0;
}

static NSPanel *border_panel(void) {
    if (g_border) return g_border;
    NSPanel *p = [[NSPanel alloc] initWithContentRect:NSZeroRect
                                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                              backing:NSBackingStoreBuffered
                                                defer:YES];
    g2_hud_panel_configure(p, NSNormalWindowLevel, YES);
    p.floatingPanel = NO; // the normal level, below Orlok's launcher
    // Transient: Mission Control moves the windows away from under it.
    p.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorTransient | NSWindowCollectionBehaviorIgnoresCycle;
    p.ignoresMouseEvents = YES;
    p.hasShadow = NO;
    p.restorable = NO;
    p.accessibilityElement = NO;
    NSView *view = [[NSView alloc] initWithFrame:NSZeroRect];
    view.wantsLayer = YES;
    view.layer.cornerCurve = kCACornerCurveContinuous;
    p.contentView = view;
    g_border = p;
    return p;
}

void switchblade_tiling_border_hide(void) {
    g_border_wid = 0;
    [g_border orderOut:nil];
}

void switchblade_tiling_border_raise(void) {
    if (g_border_wid) [g_border orderWindow:NSWindowAbove relativeTo:(NSInteger)g_border_wid];
}

void switchblade_tiling_border_hold(bool dragging) {
    if (dragging && !g_border_held) switchblade_tiling_border_hide();
    g_border_held = dragging;
}

uint64_t switchblade_mac_tiling_border(uint64_t host, const uint8_t *bytes, uint64_t len) {
    SwitchbladeDesktop *d = desktop_for(host);
    if (!d || d->headless) return 0uLL;
    if (g_border_held) return 1uLL;
    @autoreleasepool {
        NSArray<NSString *> *f = [g2_ns_from_utf8(bytes, len) componentsSeparatedByString:@"\t"];
        if (f.count != 7) {
            switchblade_tiling_border_hide();
            return len == 0 ? 1uLL : 0uLL;
        }
        CGFloat h = f[4].doubleValue, width = f[5].doubleValue;
        CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
        uint32_t rgb = (uint32_t)f[6].longLongValue;
        NSPanel *p = border_panel();
        CALayer *layer = p.contentView.layer;
        [CATransaction begin];
        CATransaction.disableActions = YES;
        layer.borderWidth = width;
        layer.cornerRadius = border_window_radius() + width;
        layer.borderColor = [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0 green:((rgb >> 8) & 0xFF) / 255.0 blue:(rgb & 0xFF) / 255.0 alpha:1.0].CGColor;
        [p setFrame:NSMakeRect(f[1].doubleValue, top - f[2].doubleValue - h, f[3].doubleValue, h) display:YES];
        [CATransaction commit];
        g_border_wid = (uint32_t)f[0].longLongValue;
        switchblade_tiling_border_raise();
        return 1uLL;
    }
}
