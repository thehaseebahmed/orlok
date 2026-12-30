// Shared by tiling_mac.m and tiling_guard_mac.m.
#pragma once
#include "desktop_internal.h"

// Start the helper that puts the windows back if Orlok ends without doing so. Once per run.
DESKTOP_INTERNAL void switchblade_tiling_guard_start(NSString *ledger);
