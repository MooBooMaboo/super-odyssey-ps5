// Desktop subsystems the PS5 title doesn't link (yet): the ImGui overlay menu (runtime/ui/menu.mm), Discord, the
// updater and its downloads, XInput and Switch 2 controllers. Each answers as the desktop runtime does with the feature
// off or its device absent.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../download.h"
#include "../rt.h"

// ---- the overlay menu: never open; the game's own pause menu and its Options rows (runtime/ui/game_page.mm) remain
bool menu_handle_event(const SDL_Event *e) { (void)e; return false; }
bool menu_is_open(void) { return false; }
bool menu_input_captured(void) { return false; }
bool menu_overlay_lockfree(void) { return true; }
bool menu_stats_visible(void) { return false; }
bool menu_live_picture_px(float r[4]) { (void)r; return false; }
void menu_apply_window_requests(void *sdl_window) { (void)sdl_window; }
void menu_render(void *cmd, uint32_t target_w, uint32_t target_h) { (void)cmd, (void)target_w, (void)target_h; }
void menu_request_open(void) { LOG("[ps5] no overlay menu on the PS5\n"); }
void menu_request_open_cat(int cat) { (void)cat; LOG("[ps5] no overlay menu on the PS5\n"); }
void menu_request_quit(void) {
    extern void ps5_exit_title(void);  // (Exit Game: the title closes, as the desktop's "Quit game?" Yes does)
    LOG("[ps5] Exit Game: the title closes\n");
    ps5_exit_title();
}
void menu_test_open(void) {}
void menu_notice_run(const char *title, const char *text) { LOG("[ps5] %s: %s\n", title, text); }
void menu_notice_close(void) {}

// ---- Discord, the updater, downloads, other controllers
void discord_start(void) {}
void discord_set_stage(const char *stage) { (void)stage; }
void updater_auto_check(void) {}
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
