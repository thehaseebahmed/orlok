// Single source of truth for Orlok user-facing branding across macOS, Linux, and Windows hosts.
// Keep internal C/ObjC ABI symbols (switchblade_mac_*, switchblade_abi.h) unchanged for clean upstream merges.
#pragma once

#include <stdlib.h>

#define BRAND_NAME "Orlok"
#define BRAND_NAME_W L"Orlok"
#define BRAND_CLI "orlok"
#define BRAND_CLI_W L"orlok"
#define BRAND_CLI_DEV "orlok-dev"
#define BRAND_CLI_DEV_W L"orlok-dev"
#define BRAND_DIR "orlok"
#define BRAND_DIR_W L"Orlok"
#define BRAND_APP_MAC "Orlok.app"
#define BRAND_APP_MAC_DEV "Orlok Dev.app"
#define BRAND_BUNDLE_ID "com.thehaseebahmed.orlok"
#define BRAND_DEV_BUNDLE_ID "com.thehaseebahmed.orlok.dev"
#define BRAND_AUMID_W L"TheHaseebAhmed.Orlok"
#define BRAND_SCHEME "orlok"
#define BRAND_REPO_URL "https://github.com/thehaseebahmed/orlok"

static inline const char *brand_getenv(const char *primary, const char *fallback) {
    const char *v = primary ? getenv(primary) : NULL;
    if (v && v[0]) return v;
    v = fallback ? getenv(fallback) : NULL;
    return (v && v[0]) ? v : NULL;
}
