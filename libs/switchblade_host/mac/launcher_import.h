// Bounded macOS file picker and raw reader for launcher and snippet export imports.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Wire prefix written before raw file bytes: "J\n" (JSON/rayconfig), "A\n" (Alfred/zip), or "T\n" (text export).
#define LAUNCHER_IMPORT_PREFIX_BYTES    2u
#define LAUNCHER_IMPORT_MAX_INPUT_BYTES (8u * 1024u * 1024u)
#define LAUNCHER_IMPORT_MAX_OUT_BYTES   (2u * 1024u * 1024u)
#define LAUNCHER_IMPORT_MAX_TEXT_BYTES  (1u * 1024u * 1024u)

// Modal picker guard: read by should_suppress_blur and key-window observer while NSOpenPanel is open.
bool    launcher_import_begin(void);
void    launcher_import_end(void);
bool    launcher_import_panel_active(void);

// Synchronous modal NSOpenPanel (main thread only). Returns bytes written, 0 on cancel, -1 on error.
int64_t launcher_import_pick_modal(uint8_t *buf, uint64_t cap);

// Bounded O_NOFOLLOW reader shared with the native test harness. Returns bytes written or -1 on error.
int64_t launcher_import_read_path(const char *path, uint8_t *buf, uint64_t cap);
