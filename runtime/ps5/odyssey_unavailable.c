// Desktop subsystems the PS5 title doesn't link (yet): Discord, the
// updater and its downloads, XInput and Switch 2 controllers. Each answers as the desktop runtime does with the feature
// off or its device absent.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../download.h"
#include "../updater.h"
#include <string.h>
#include "../rt.h"

// ---- Discord, the updater, downloads, other controllers
void discord_start(void) {}
void discord_set_stage(const char *stage) { (void)stage; }
void updater_auto_check(void) {}
// (UPD_UNCONFIGURED: the menu's Updates row says there is nothing to check)
void updater_status(UpdStatus *out) { if (out) memset(out, 0, sizeof *out), out->state = UPD_UNCONFIGURED; }
void updater_check(void) {}
void updater_install(void) {}
void updater_restart(void) {}
const char *updater_repo(void) { return ""; }

// ---- the desktop's setup page (runtime/ui/setup.mm: game files, keys, the manual): the PS5's come from the PC
void setup_draw(float scale, void *font, void *font_big) { (void)scale, (void)font, (void)font_big; }
// (menu.mm declares it in C++ without extern "C": its mangled name)
bool setup_config_shown_cxx(void) __asm__("_Z18setup_config_shownv");
bool setup_config_shown_cxx(void) { return false; }
bool setup_manual_add(const char *package, const char *keys) { (void)package, (void)keys; return false; }
int setup_manual_status(char *why, size_t why_size) { if (why && why_size) snprintf(why, why_size, "not on the PS5"); return 0; }
bool setup_manual_installed(void) { return false; }
const char *setup_manual_find_keys(const char *package) { (void)package; return ""; }
bool download_https_file(const char *url, const char *path, uint64_t limit, DownloadProgress progress, void *ctx,
                         char *why, size_t cap) {
    (void)url, (void)path, (void)limit, (void)progress, (void)ctx;
    if (why && cap) snprintf(why, cap, "no downloads on the PS5");
    return false;
}
void xinput_fallback_start(void) {}
void switch2_start(void) {}
int switch2_owns(uint32_t sdl_id) { (void)sdl_id; return 0; }
int switch2_rumble_hd(uint32_t sdl_id, const float v[2][4]) { (void)sdl_id, (void)v; return -1; }
