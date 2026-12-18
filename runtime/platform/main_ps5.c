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
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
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

// A system notification (the corner pop-up): why the title closes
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

// The first start's work (setup_main, on a thread of its own) and what the screen shows of it (setup_run)
void ui_window_init(void);  // runtime/nvn/vulkan/device.c
void vk_present_progress(float done, const char *const lines[4]);
enum { SETUP_NONE, SETUP_IMPORT, SETUP_VIDEOS, SETUP_GENERATE, SETUP_COMPILE, SETUP_LINK, SETUP_SAVE };
static struct {
    atomic_int step;  // (SETUP_NONE: nothing to wait for, a later start - no screen)
    _Atomic uint64_t done, total;
    atomic_bool imported, finished;
    bool ok;  // (with why: read once finished)
    char why[512];
} g_setup;

static void setup_step(int step, uint64_t done, uint64_t total) {
    atomic_store(&g_setup.done, done);
    atomic_store(&g_setup.total, total);
    atomic_store(&g_setup.step, step);
}

#ifdef GAMECODE_CONSOLE
#include "../gamecode_compile.h"
bool ps5_gamecode_prepare(const char *exefs, unsigned threads, GameCodeProgress progress, void *context, char *why,
                          size_t why_size);
// The compile's total is known only at its end: 1.4.1's files (main, subsdk0, sdk and the entry)
#define GAMECODE_FILES 427
static void gamecode_progress(void *unused, const char *stage, size_t done, size_t total) {
    (void)unused;
    if (!strcmp(stage, "compile") || !strcmp(stage, "cache"))
        setup_step(SETUP_COMPILE, done, total ? total : done > GAMECODE_FILES ? done : GAMECODE_FILES);
    else if (!strcmp(stage, "linking")) setup_step(SETUP_LINK, 0, 1);
    else if (!strcmp(stage, "saving")) setup_step(SETUP_SAVE, 0, 1);
    else if (!strcmp(stage, "generate") && atomic_load(&g_setup.step) < SETUP_COMPILE)  // (they overlap)
        setup_step(SETUP_GENERATE, done, total);
}
#endif

// The first start's import: the player's own Super Mario Odyssey package (NSP or XCI, and the 1.4.1 update's) and
// their prod.keys, put in <data root>/import/, read in place (runtime/nxpkg.c) into extracted/ - the code modules, the
// RomFS image. Written to extracted.part/ and renamed when complete, so an interrupted import starts over.
#define IMPORT_DIR DATA_ROOT "/import"
static void import_progress(uint64_t done, uint64_t total) { setup_step(SETUP_IMPORT, done, total); }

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
    LOG("[ps5] importing the game files%s\n", *update ? " and the update" : "");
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

// Everything the game needs that is made once: the import, the videos, the game code
static bool setup(char *why, size_t why_size) {
    struct stat st;
    if (stat("extracted/exefs/main", &st) || stat("extracted/romfs.bin", &st)) {
        uint64_t t0 = plat_now_ns();
        atomic_store(&g_setup.imported, true);
        setup_step(SETUP_IMPORT, 0, 0);
        if (!import_game(why, why_size)) return false;
        LOG("[ps5] game files imported from " IMPORT_DIR " (%.1f s)\n", (plat_now_ns() - t0) / 1e9);
    }
    // The game's videos (hle/movie.c: the help videos, the world map) are read as loose files, as the desktop
    // installer leaves them: unpacked from romfs.bin once, into a temporary folder renamed when complete
    if (stat("extracted/romfs/MovieData", &st)) {
        char failed[256] = "";
        uint64_t t0 = plat_now_ns();
        setup_step(SETUP_VIDEOS, 0, 0);
        mkdir("extracted/romfs", 0755);
        bool ok = romfs_image_extract_dir("extracted/romfs.bin", "MovieData", "extracted/romfs/MovieData.part", failed, sizeof failed) &&
                  rename("extracted/romfs/MovieData.part", "extracted/romfs/MovieData") == 0;
        LOG("[ps5] the game's videos %s (%.1f s)%s%s\n", ok ? "unpacked from romfs.bin" : "not unpacked",
            (plat_now_ns() - t0) / 1e9, ok ? "" : ": ", ok ? "" : failed);
    }
#ifdef GAMECODE_CONSOLE
    // the store version: the game code is built here from the player's own exefs, once (then loaded from cache)
    char failed[400] = "";
    if (!ps5_gamecode_prepare(DATA_ROOT "/extracted/exefs", 8, gamecode_progress, NULL, failed, sizeof failed)) {
        snprintf(why, why_size, "could not build the game code: %s", failed);
        return false;
    }
#endif
    return true;
}

static void *setup_main(void *unused) {
    (void)unused;
    g_setup.ok = setup(g_setup.why, sizeof g_setup.why);
    atomic_store(&g_setup.finished, true);
    return NULL;
}

// How far the whole is (0..1), and the step in words. An import reads the whole game, about as long as the build.
static float setup_progress(char *text, size_t n) {
    int step = atomic_load(&g_setup.step);
    uint64_t done = atomic_load(&g_setup.done), total = atomic_load(&g_setup.total);
    float part = total ? fminf((float)done / (float)total, 1) : 0, code = atomic_load(&g_setup.imported) ? 0.45f : 0;
    switch (step) {
    case SETUP_IMPORT:
        if (total) snprintf(text, n, "Importing your game files: %.1f of %.1f GB", done / 1e9, total / 1e9);
        else snprintf(text, n, "Reading your game files");
        return 0.42f * part;
    case SETUP_VIDEOS: snprintf(text, n, "Unpacking the game's videos"); return code ? 0.42f : 0;
    case SETUP_GENERATE: snprintf(text, n, "Translating the game code"); return code + (1 - code) * 0.10f * part;
    case SETUP_COMPILE:
        snprintf(text, n, "Building the game code: %llu of %llu", (unsigned long long)done, (unsigned long long)total);
        return code + (1 - code) * (0.10f + 0.86f * part);
    case SETUP_LINK: snprintf(text, n, "Putting the game code together"); return code + (1 - code) * 0.97f;
    case SETUP_SAVE: snprintf(text, n, "Saving it for the next starts"); return code + (1 - code) * 0.98f;
    default: snprintf(text, n, "Starting"); return 0;
    }
}

// Runs setup() and shows its progress. The window is opened only when there is something to wait for, so a later start
// is as it was; a failure's reason stays on the screen for a while, then the title closes.
static void setup_run(void) {
    pthread_attr_t attr;
    pthread_t thread;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 16u << 20);
    int rc = pthread_create(&thread, &attr, setup_main, NULL);
    pthread_attr_destroy(&attr);
    if (rc) {
        notify("Super Odyssey can't start: no thread for its setup (%d)", rc);
        ps5_exit_title();
    }
    uint64_t t0 = plat_now_ns();
    bool screen = false;
    float shown = 0;  // (never backwards)
    while (!atomic_load(&g_setup.finished)) {
        if (atomic_load(&g_setup.step) == SETUP_NONE) {
            usleep(10000);
            continue;
        }
        if (!screen) ui_window_init();
        screen = true;
        char percent[16], step[128], note[128];
        shown = fmaxf(shown, setup_progress(step, sizeof step));
        unsigned seconds = (unsigned)((plat_now_ns() - t0) / 1000000000ull);
        snprintf(percent, sizeof percent, "%d%%", (int)(shown * 100));
        snprintf(note, sizeof note, "First start only, usually 5 to 10 minutes. Keep the PS5 on.   Time so far: %u:%02u",
                 seconds / 60, seconds % 60);
        vk_present_progress(shown, (const char *const[]){"Setting up Super Odyssey", percent, step, note});
        usleep(100000);
    }
    pthread_join(thread, NULL);
    if (g_setup.ok) {
        if (screen) vk_present_progress(1, (const char *const[]){"Setting up Super Odyssey", "100%", "Starting the game", ""});
        return;
    }
    notify("Super Odyssey can't start: %s", g_setup.why);
    ui_window_init();  // (nothing when it is open)
    for (int i = 0; i < 300; i++) {
        vk_present_progress(-1, (const char *const[]){"Super Odyssey can't start", "", g_setup.why,
                                                      "Super Odyssey closes by itself in 30 seconds. Fix this, then start it again."});
        usleep(100000);
    }
    ps5_exit_title();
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
    settings_load();
    ps5_log_init(false);
    kernel_memory_layout_init(false);  // (extended memory: the window can't grow on the PS5, platform/ps5.c)
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) LOG("[audio] AudioOut init failed: %s\n", SDL_GetError());
    setup_run();
    rt_main_boot("extracted");
    int reboot = ui_run();  // (window loop; returns when a restart is asked for)
    LOG("[ps5] %s requested: no in-place restart on the PS5, the title closes (start it again)\n",
        reboot ? "a restart" : "an exit");
    ps5_exit_title();
}
