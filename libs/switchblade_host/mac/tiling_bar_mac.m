// The workspaces in the menu bar while tiling is on: every number, the active one filled in. It is
// an item of its own beside Orlok's icon, so either can be moved or hidden without the other.
#include "tiling_mac.h"

#define BAR_CELL_W 19.0
#define BAR_CELL_H 16.0
#define BAR_MAX    9

static NSStatusItem *g_bar;
static uint64_t g_bar_host;
static NSUInteger g_bar_count;

@interface SBTileBarTarget : NSObject
- (void)clicked:(id)sender;
@end
@implementation SBTileBarTarget
- (void)clicked:(id)sender {
    (void)sender;
    NSStatusBarButton *b = g_bar.button;
    NSEvent *e = NSApp.currentEvent;
    SwitchbladeDesktop *d = desktop_for(g_bar_host);
    if (!b || !e || !d || g_bar_count == 0) return;
    CGFloat x = [b convertPoint:e.locationInWindow fromView:nil].x - (NSWidth(b.bounds) - (CGFloat)g_bar_count * BAR_CELL_W) / 2.0;
    int32_t i = (int32_t)floor(x / BAR_CELL_W);
    desktop_post_menu(d, SWITCHBLADE_MENU_TILING_GO, MAX(0, MIN(i, (int32_t)g_bar_count - 1)));
}
@end

// `states` has one letter per workspace: a active, s shown on another display, o has windows, e empty.
// A template image: macOS gives it the menu bar's own colour, light or dark.
static NSImage *bar_image(NSString *states) {
    NSUInteger n = states.length;
    NSImage *img = [NSImage imageWithSize:NSMakeSize((CGFloat)n * BAR_CELL_W, BAR_CELL_H) flipped:NO drawingHandler:^BOOL(NSRect r) {
        (void)r;
        for (NSUInteger i = 0; i < n; i++) {
            unichar s = [states characterAtIndex:i];
            NSRect cell = NSMakeRect((CGFloat)i * BAR_CELL_W + 1.0, 0.0, BAR_CELL_W - 2.0, BAR_CELL_H);
            CGFloat alpha = s == 'e' ? 0.4 : 1.0;
            NSBezierPath *pill = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(cell, 0.75, 0.75) xRadius:4.0 yRadius:4.0];
            pill.lineWidth = 1.5;
            [NSColor.blackColor set];
            if (s == 'a') [pill fill];
            if (s == 's') [pill stroke];
            NSDictionary *attr = @{ NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:11.5 weight:s == 'e' ? NSFontWeightRegular : NSFontWeightSemibold],
                                    NSForegroundColorAttributeName: [NSColor.blackColor colorWithAlphaComponent:alpha] };
            NSString *text = [NSString stringWithFormat:@"%lu", (unsigned long)i + 1];
            NSSize size = [text sizeWithAttributes:attr];
            // The active number is cut out of its pill.
            if (s == 'a') NSGraphicsContext.currentContext.compositingOperation = NSCompositingOperationDestinationOut;
            [text drawAtPoint:NSMakePoint(NSMidX(cell) - size.width / 2.0, NSMidY(cell) - size.height / 2.0) withAttributes:attr];
            NSGraphicsContext.currentContext.compositingOperation = NSCompositingOperationSourceOver;
        }
        return YES;
    }];
    img.template = YES;
    return img;
}

uint64_t switchblade_mac_tiling_bar(uint64_t host, const uint8_t *bytes, uint64_t len) {
    if (switchblade_desktop_is_headless()) return 0uLL;
    NSString *states = g2_ns_from_utf8(bytes, len);
    if (states.length == 0) {
        if (g_bar) [NSStatusBar.systemStatusBar removeStatusItem:g_bar];
        g_bar = nil;
        return 1uLL;
    }
    if (states.length > BAR_MAX) return 0uLL;
    static SBTileBarTarget *target;
    if (!target) target = [[SBTileBarTarget alloc] init];
    g_bar_host = host;
    g_bar_count = states.length;
    if (!g_bar) {
        g_bar = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
        g_bar.autosaveName = @"OrlokWorkspaces";
        g_bar.button.target = target;
        g_bar.button.action = @selector(clicked:);
        g_bar.button.toolTip = @"Workspaces: click one to go there";
    }
    g_bar.button.image = bar_image(states);
    NSUInteger at = [states rangeOfString:@"a"].location;
    g_bar.button.accessibilityLabel = at == NSNotFound ? @"Workspaces"
        : [NSString stringWithFormat:@"Workspace %lu of %lu", (unsigned long)at + 1, (unsigned long)states.length];
    return 1uLL;
}
