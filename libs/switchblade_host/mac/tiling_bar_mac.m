// The workspaces in the menu bar while tiling is on: the ones with windows, the active one
// filled in. It is an item of its own beside Orlok's icon, so either can be moved or hidden without the other.
#include "tiling_mac.h"

#define BAR_CELL_W 21.0
#define BAR_CELL_H 17.0
#define BAR_FONT   12.75
#define BAR_MAX    9

static NSStatusItem *g_bar;
static uint64_t g_bar_host;
static NSString *g_bar_states; // two letters per workspace: its number and its state

@interface SBTileBarTarget : NSObject
- (void)clicked:(id)sender;
@end
@implementation SBTileBarTarget
- (void)clicked:(id)sender {
    (void)sender;
    NSStatusBarButton *b = g_bar.button;
    NSEvent *e = NSApp.currentEvent;
    SwitchbladeDesktop *d = desktop_for(g_bar_host);
    NSInteger n = (NSInteger)g_bar_states.length / 2;
    if (!b || !e || !d || n == 0) return;
    CGFloat x = [b convertPoint:e.locationInWindow fromView:nil].x - (NSWidth(b.bounds) - (CGFloat)n * BAR_CELL_W) / 2.0;
    NSInteger i = MAX(0, MIN((NSInteger)floor(x / BAR_CELL_W), n - 1));
    desktop_post_menu(d, SWITCHBLADE_MENU_TILING_GO, (int32_t)([g_bar_states characterAtIndex:(NSUInteger)i * 2] - '1'));
}
@end

// State a is the active workspace, s one shown on another display, o one with windows.
// A template image: macOS gives it the menu bar's own colour, light or dark.
static NSImage *bar_image(NSString *states) {
    NSUInteger n = states.length / 2;
    NSImage *img = [NSImage imageWithSize:NSMakeSize((CGFloat)n * BAR_CELL_W, BAR_CELL_H) flipped:NO drawingHandler:^BOOL(NSRect r) {
        (void)r;
        for (NSUInteger i = 0; i < n; i++) {
            unichar s = [states characterAtIndex:i * 2 + 1];
            NSRect cell = NSMakeRect((CGFloat)i * BAR_CELL_W + 1.0, 0.0, BAR_CELL_W - 2.0, BAR_CELL_H);
            NSBezierPath *pill = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(cell, 0.75, 0.75) xRadius:4.5 yRadius:4.5];
            pill.lineWidth = 1.5;
            [NSColor.blackColor set];
            if (s == 'a') [pill fill];
            if (s == 's') [pill stroke];
            NSDictionary *attr = @{ NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:BAR_FONT weight:NSFontWeightSemibold],
                                    NSForegroundColorAttributeName: NSColor.blackColor };
            NSString *text = [states substringWithRange:NSMakeRange(i * 2, 1)];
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
    if (states.length > BAR_MAX * 2) return 0uLL;
    static SBTileBarTarget *target;
    if (!target) target = [[SBTileBarTarget alloc] init];
    g_bar_host = host;
    g_bar_states = states;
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
        : [NSString stringWithFormat:@"Workspace %C", [states characterAtIndex:at - 1]];
    return 1uLL;
}
