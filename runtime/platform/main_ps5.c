// PS5 title entry (PPSA90310): the game on its guest thread, the VideoOut window and renderer on the main thread
// (ui_run). The game files are prepared on the PC and copied to the console: no keys and no setup page here.
//   /data/odyssey/                     the data root (settings, saves, shader caches)
//   /data/odyssey/extracted/exefs      main, main.npdm, rtld, sdk, subsdk0 (Super Mario Odyssey 1.4.1, decrypted)
//   /data/odyssey/extracted/romfs.bin  the RomFS image, base + update (runtime/romfs_build.c's format)
// The game code is linked into the title (libgamecode.a, runtime/gamelib.c).
// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL3/SDL.h>
#include <errno.h>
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
        fprintf(stderr, "FATAL: game files missing: copy extracted/exefs/ and extracted/romfs.bin to %s\n", DATA_ROOT);
        ps5_exit_title();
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
    rt_main_boot("extracted");
    int reboot = ui_run();  // (window loop; returns when a restart is asked for)
    LOG("[ps5] %s requested: no in-place restart on the PS5, the title closes (start it again)\n",
        reboot ? "a restart" : "an exit");
    ps5_exit_title();
}
