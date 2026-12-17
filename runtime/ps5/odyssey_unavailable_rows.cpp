// The overlay menu's option categories (runtime/ui/menu.mm, ImGui) for the game's pause-menu Options page
// (runtime/ui/game_page.mm): none on the PS5 yet, so the page lists no categories.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../ui/game_page.h"
// shortcut: no in-game Options rows until menu.mm's pages build without ImGui (or ImGui's core is linked)
int native_cat_count(void) { return 0; }
bool native_cat_rows(int cat) { (void)cat; return false; }
void native_cat_run(int cat) { (void)cat; }
const char *native_cat_name(int cat) { (void)cat; return ""; }
