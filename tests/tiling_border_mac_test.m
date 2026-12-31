// Standalone test for libs/switchblade_host/mac/tiling_border_mac.m: where the border around the
// window with the focus goes, that it lets clicks through below the launcher, and that a drag hides
// it. Never orders a window onto the screen.
//
// Compile & run:
//   xcrun clang -std=c23 -fobjc-arc -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 \
//     -Ilibs/switchblade_host/mac -Ilibs/ui/mac -framework Cocoa -framework QuartzCore \
//     tests/tiling_border_mac_test.m -o /tmp/tiling_border_mac_test && /tmp/tiling_border_mac_test
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#undef NDEBUG
#include <assert.h>

#include "desktop_internal.h"

_Atomic(SwitchbladeDesktop *) g_desktop;

#include "tiling_border_mac.m"

static NSInteger g_above;  // the window it was last put above
static NSInteger g_orders; // how often it was put on screen
static bool g_on_screen;

@interface NSWindow (TestHooks)
- (void)test_orderWindow:(NSWindowOrderingMode)place relativeTo:(NSInteger)other;
- (void)test_orderOut:(id)sender;
@end
@implementation NSWindow (TestHooks)
- (void)test_orderWindow:(NSWindowOrderingMode)place relativeTo:(NSInteger)other {
    assert(place == NSWindowAbove);
    g_above = other;
    g_orders++;
    g_on_screen = true;
}
- (void)test_orderOut:(id)sender {
    (void)sender;
    g_on_screen = false;
}
@end

static void swap(SEL real, SEL fake) {
    method_exchangeImplementations(class_getInstanceMethod(NSWindow.class, real), class_getInstanceMethod(NSWindow.class, fake));
}

static uint64_t draw(const char *border) { return switchblade_mac_tiling_border(1, (const uint8_t *)border, strlen(border)); }

static const char *LEFT = "42\t5\t35\t794\t890\t3\t255";

static void test_border_is_drawn_above_its_window(void) {
    assert(draw(LEFT) == 1 && g_on_screen && g_above == 42);
    CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
    assert(NSEqualRects(g_border.frame, NSMakeRect(5, top - 35 - 890, 794, 890)));
    CALayer *layer = g_border.contentView.layer;
    assert(layer.borderWidth == 3.0 && layer.cornerRadius > 3.0);
    const CGFloat *rgb = CGColorGetComponents(layer.borderColor);
    assert(rgb[0] == 0.0 && rgb[1] == 0.0 && fabs(rgb[2] - 1.0) < 0.001 && CGColorGetAlpha(layer.borderColor) == 1.0);
}

static void test_border_stays_out_of_the_way(void) {
    assert(g_border.ignoresMouseEvents && !g_border.canBecomeKeyWindow && !g_border.canBecomeMainWindow);
    assert(g_border.level == NSNormalWindowLevel && g_border.level < NSStatusWindowLevel);
    assert(!g_border.opaque && !g_border.hasShadow && !g_border.hidesOnDeactivate);
}

static void test_raised_windows_do_not_bury_it(void) {
    NSInteger before = g_orders;
    switchblade_tiling_border_raise();
    assert(g_orders == before + 1 && g_above == 42);
}

static void test_no_border_without_a_window(void) {
    assert(draw("") == 1 && !g_on_screen);
    switchblade_tiling_border_raise();
    assert(!g_on_screen);
    assert(draw(LEFT) == 1 && draw("42\tbroken") == 0 && !g_on_screen);
}

// "a drag hides the border until the window lands"
static void test_drag_hides_it_until_the_window_lands(void) {
    assert(draw(LEFT) == 1 && g_on_screen);
    switchblade_tiling_border_hold(true);
    assert(!g_on_screen);
    // A report during the drag still has the old place, and raises nothing.
    assert(draw(LEFT) == 1);
    switchblade_tiling_border_raise();
    assert(!g_on_screen);
    switchblade_tiling_border_hold(false);
    assert(!g_on_screen);
    assert(draw("42\t805\t35\t794\t890\t3\t255") == 1 && g_on_screen && NSMinX(g_border.frame) == 805);
}

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        swap(@selector(orderWindow:relativeTo:), @selector(test_orderWindow:relativeTo:));
        swap(@selector(orderOut:), @selector(test_orderOut:));
        static SwitchbladeDesktop desktop;
        desktop.host = 1;
        atomic_store(&g_desktop, &desktop);
        test_border_is_drawn_above_its_window();
        test_border_stays_out_of_the_way();
        test_raised_windows_do_not_bury_it();
        test_no_border_without_a_window();
        test_drag_hides_it_until_the_window_lands();
        desktop.headless = true;
        assert(draw(LEFT) == 0);
        printf("tiling_border_mac_test: all tests passed\n");
    }
    return 0;
}
