// PS5 title entry (PPSA90310): the game on its guest thread, the VideoOut window and renderer on the main thread
// (ui_run).
//   /data/odyssey/                     the data root (settings, saves, shader caches)
//   /data/odyssey/import/              the player's own NSP / XCI (and the update's) and prod.keys: read on the first
//                                      start into extracted/ (import_game)
//   /data/odyssey/extracted/exefs      main, main.npdm, rtld, sdk, subsdk0 (Super Mario Odyssey 1.4.1, decrypted)
//   /data/odyssey/extracted/romfs.bin  the RomFS image, base + update (runtime/romfs_build.c's format)
// The game code: linked into the title (libgamecode.a), or - the store version (GAMECODE_CONSOLE) - built on the
// first start from extracted/exefs (runtime/platform/gamecode_ps5.c) and cached.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL3/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <stdarg.h>
#include <stdbool.h>
#include <ps5platform/klog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../kernel.h"
#include "../nxpkg.h"
#include "../paths.h"
#include "../platform.h"
#include "../rt.h"
#include "../settings.h"

#define DATA_ROOT "/data/odyssey"

int sceSystemServiceLoadExec(const char *path, const char *const *argv);
int sceKernelDebugOutText(int channel, const char *text);
void rt_main_boot(const char *root);  // runtime/main.c: boot()

void ps5_exit_title(void) {
    fflush(stderr);
    sceSystemServiceLoadExec("exit", NULL);
    for (;;) sleep(1);
}

// A system notification (the corner pop-up): the first start's progress, and why the title closes
int sceKernelSendNotificationRequest(int, void *, size_t, int);
static void notify(const char *fmt, ...) {
    struct { char reserved[45]; char message[3075]; } request;
    memset(&request, 0, sizeof request);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(request.message, sizeof request.message, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[ps5] %s\n", request.message);
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

#ifdef GAMECODE_CONSOLE
#include "../gamecode_compile.h"
bool ps5_gamecode_prepare(const char *exefs, unsigned threads, GameCodeProgress progress, void *context, char *why,
                          size_t why_size);
// ~410 files (main, subsdk0, sdk and the entry): the compile's total is known only at its end
#define GAMECODE_FILES_ESTIMATE 410
static void gamecode_progress(void *unused, const char *stage, size_t done, size_t total) {
    (void)unused;
    static int shown = -1;
    if (!strcmp(stage, "compile") || !strcmp(stage, "cache")) {
        size_t of = total ? total : GAMECODE_FILES_ESTIMATE;
        int percent = (int)(done * 100 / (of > done ? of : done));
        if (percent / 10 != shown / 10) {
            shown = percent;
            notify("Super Odyssey: building the game code from your game files, %d%%", percent);
        }
    } else if (!strcmp(stage, "linking") && !done) {
        notify("Super Odyssey: linking the game code");
    }
}
#endif

// The first start's import: the player's own Super Mario Odyssey package (NSP or XCI, and the 1.4.1 update's) and
// their prod.keys, put in <data root>/import/, read in place (runtime/nxpkg.c) into extracted/ - the code modules, the
// RomFS image. Written to extracted.part/ and renamed when complete, so an interrupted import starts over.
#define IMPORT_DIR DATA_ROOT "/import"
static void import_progress(uint64_t done, uint64_t total) {
    static int shown = -1;
    int percent = total ? (int)(done * 100 / total) : 0;
    if (percent / 10 != shown / 10) {
        shown = percent;
        notify("Super Odyssey: importing the game data from your game file, %d%%", percent);
    }
}

static bool package_name(const char *name) {
    size_t n = strlen(name);
    return n > 4 && (!strcasecmp(name + n - 4, ".nsp") || !strcasecmp(name + n - 4, ".xci"));
}

static bool import_game(char *why, size_t why_size) {
    char keys[300], base[600] = "", update[600] = "";
    snprintf(keys, sizeof keys, IMPORT_DIR "/prod.keys");
    struct stat st;
    if (stat(keys, &st)) {
        snprintf(why, why_size, "put your Super Mario Odyssey NSP (and its update) and your prod.keys in " IMPORT_DIR);
        return false;
    }
    DIR *d = opendir(IMPORT_DIR);
    if (!d) {
        snprintf(why, why_size, "cannot open " IMPORT_DIR);
        return false;
    }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!package_name(e->d_name)) continue;
        char path[600], ignored[256];
        snprintf(path, sizeof path, IMPORT_DIR "/%s", e->d_name);
        NxPkg *p = nxpkg_open_update(path, keys, ignored, sizeof ignored);
        if (p) snprintf(update, sizeof update, "%s", path);
        else if ((p = nxpkg_open(path, keys, ignored, sizeof ignored))) snprintf(base, sizeof base, "%s", path);
        nxpkg_close(p);
    }
    closedir(d);
    if (!*base) {
        snprintf(why, why_size, "no Super Mario Odyssey game file (NSP or XCI) in " IMPORT_DIR
                 " that your prod.keys can open");
        return false;
    }
    notify("Super Odyssey: first start - importing your game files%s", *update ? " and the update" : "");
    NxPkg *p = nxpkg_open(base, keys, why, why_size), *u = *update ? nxpkg_open_update(update, keys, why, why_size) : NULL;
    if (!p || (*update && !u)) {
        nxpkg_close(p), nxpkg_close(u);
        return false;
    }
    rt_remove_game_files("extracted.part");  // (an interrupted import's)
    mkdir("extracted.part", 0755);
    bool ok = nxpkg_extract_exefs(u ? u : p, "extracted.part/exefs", why, why_size);
    if (ok && loader_peek_game("extracted.part/exefs/main") != GAME_ODYSSEY) {
        snprintf(why, why_size, "that isn't Super Mario Odyssey 1.0.0 (or its 1.4.1 update)");
        ok = false;
    }
    if (ok) ok = u ? nxpkg_extract_romfs_patched(p, u, "extracted.part/romfs.bin", import_progress, why, why_size)
                   : nxpkg_extract_romfs(p, "extracted.part/romfs.bin", import_progress, why, why_size);
    nxpkg_close(p), nxpkg_close(u);
    if (ok) {
        rt_remove_game_files("extracted");
        if (rename("extracted.part", "extracted")) {
            snprintf(why, why_size, "cannot rename extracted.part (%s)", strerror(errno));
            ok = false;
        }
    }
    if (!ok) rt_remove_game_files("extracted.part");
    return ok;
}

int main(void) {
    sceKernelDebugOutText(0, "odyssey: PPSA90310 startup\n");
    if (ps5_klog_capture_stderr("odyssey: ") != 0) {
        sceKernelDebugOutText(0, "odyssey: cannot capture stderr\n");
        ps5_exit_title();
    }
    if (!plat_reserve_guest_space(GUEST_RESERVE_LO, GUEST_HI)) {
        fprintf(stderr, "FATAL: guest address range %llx-%llx is not free\n", GUEST_RESERVE_LO, GUEST_HI);
        ps5_exit_title();
    }
    // RADV's own disk cache is off (a database under /app0): the renderer keeps its pipeline caches in the data root
    setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
    mkdir(DATA_ROOT, 0777);
    setenv("ODYSSEY_DATA_ROOT", DATA_ROOT, 0);
    setenv("ODYSSEY_NO_CONFIG", "1", 1);  // (no configuration page: the settings file in the data root)
    // The desktop's shader preparation runs in a process of its own (plat_spawn): none here, so the start's warm-up -
    // the pipelines of earlier runs, from cache/ - isn't held for it (nvn/vulkan/device.c prewarm_held)
    setenv("ODYSSEY_PREWARM_BEFORE_PREP", "1", 1);
    plat_init();
    rt_paths_init();  // (the data root becomes the working directory: runtime/ps5/vcwd.c)
    extern int vcwd_self_test(void);
    if (vcwd_self_test()) {
        fprintf(stderr, "FATAL: relative paths don't reach %s (runtime/ps5/vcwd.c)\n", DATA_ROOT);
        ps5_exit_title();
    }
    struct stat st;
    if (stat("extracted/exefs/main", &st) || stat("extracted/romfs.bin", &st)) {
        char why[512] = "";
        uint64_t t0 = plat_now_ns();
        if (!import_game(why, sizeof why)) {
            notify("Super Odyssey can't start: %s", why);
            ps5_exit_title();
        }
        fprintf(stderr, "[ps5] game files imported from " IMPORT_DIR " (%.1f s)\n", (plat_now_ns() - t0) / 1e9);
    }
    settings_load();
    ps5_log_init(false);
    kernel_memory_layout_init(false);  // (extended memory: the window can't grow on the PS5, platform/ps5.c)
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) LOG("[audio] AudioOut init failed: %s\n", SDL_GetError());
    // The game's videos (hle/movie.c: the help videos, the world map) are read as loose files, as the desktop
    // installer leaves them: unpacked from romfs.bin once, into a temporary folder renamed when complete
    if (stat("extracted/romfs/MovieData", &st)) {
        char why[256] = "";
        uint64_t t0 = plat_now_ns();
        mkdir("extracted/romfs", 0755);
        bool ok = romfs_image_extract_dir("extracted/romfs.bin", "MovieData", "extracted/romfs/MovieData.part", why, sizeof why) &&
                  rename("extracted/romfs/MovieData.part", "extracted/romfs/MovieData") == 0;
        LOG("[ps5] the game's videos %s (%.1f s)%s%s\n", ok ? "unpacked from romfs.bin" : "not unpacked",
            (plat_now_ns() - t0) / 1e9, ok ? "" : ": ", ok ? "" : why);
    }
#ifdef GAMECODE_CONSOLE
    {   // the store version: the game code is built here from the player's own exefs, once (then loaded from cache)
        char why[512] = "";
        struct stat cached;
        if (stat("cache/gamecode/manifest", &cached))
            notify("Super Odyssey: first start - building the game code from your game files (about half an hour, once)");
        if (!ps5_gamecode_prepare(DATA_ROOT "/extracted/exefs", 8, gamecode_progress, NULL, why, sizeof why)) {
            notify("Super Odyssey could not build the game code: %s", why);
            ps5_exit_title();
        }
    }
#endif
    rt_main_boot("extracted");
    int reboot = ui_run();  // (window loop; returns when a restart is asked for)
    LOG("[ps5] %s requested: no in-place restart on the PS5, the title closes (start it again)\n",
        reboot ? "a restart" : "an exit");
    ps5_exit_title();
}
