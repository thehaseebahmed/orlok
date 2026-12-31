// Shared by tiling_mac.m and tiling_guard_mac.m.
#pragma once
#include "desktop_internal.h"

// Start the helper that puts the windows back if Orlok ends without doing so. Once per run.
DESKTOP_INTERNAL void switchblade_tiling_guard_start(NSString *ledger);

// Put the border above its window again, after windows were raised.
DESKTOP_INTERNAL void switchblade_tiling_border_raise(void);
// While the user drags a window its border is hidden, and nothing brings it up again.
DESKTOP_INTERNAL void switchblade_tiling_border_hold(bool dragging);
DESKTOP_INTERNAL void switchblade_tiling_border_hide(void);
