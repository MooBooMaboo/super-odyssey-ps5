// SDL calls of Odyssey's runtime beyond Savage Wind's (sdl_shim_odyssey.h). The window's and the gamepad's are in
// runtime/ps5/window.c and input.c, SDL_WasInit in audio.c.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <stdarg.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

#include "../platform.h"
#include "sdl_shim.h"

void SDL_DelayNS(uint64_t ns) { plat_sleep_until_ns(plat_now_ns() + ns); }
const char *SDL_GetPlatform(void) { return "PlayStation 5"; }
const char *SDL_GetCurrentAudioDriver(void) { return "sceaudioout"; }

// ---- threads
struct SDL_Thread {
    pthread_t thread;
    SDL_ThreadFunction fn;
    void *data;
    int status;
};
static void *thread_main(void *arg) {
    SDL_Thread *t = arg;
    t->status = t->fn(t->data);
    return NULL;
}
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data) {
    SDL_Thread *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn, t->data = data;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8u << 20);  // (SDL's default on desktop is the OS's: 8 MB on Linux)
    int rc = pthread_create(&t->thread, &attr, thread_main, t);
    pthread_attr_destroy(&attr);
    if (rc) {
        char e[96];
        snprintf(e, sizeof e, "pthread_create(%s): %d", name ? name : "?", rc);
        ps5_sdl_error(strdup(e));
        free(t);
        return NULL;
    }
    return t;
}
void SDL_WaitThread(SDL_Thread *t, int *status) {
    if (!t) return;
    pthread_join(t->thread, NULL);
    if (status) *status = t->status;
    free(t);
}
void SDL_DetachThread(SDL_Thread *t) {
    // shortcut: the handle leaks (a few bytes per detached thread); they are long-lived worker threads
    if (t) pthread_detach(t->thread);
}
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority) { (void)priority; return true; }

// ---- paths
bool SDL_GetPathInfo(const char *path, SDL_PathInfo *info) {
    struct stat st;
    if (stat(path, &st)) return false;
    if (info) {
        info->type = S_ISREG(st.st_mode) ? SDL_PATHTYPE_FILE : S_ISDIR(st.st_mode) ? SDL_PATHTYPE_DIRECTORY : SDL_PATHTYPE_OTHER;
        info->size = (uint64_t)st.st_size;
        info->create_time = info->modify_time = (SDL_Time)st.st_mtime * 1000000000;
        info->access_time = (SDL_Time)st.st_atime * 1000000000;
    }
    return true;
}
bool SDL_CreateDirectory(const char *path) {
    char p[1024];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++)  // (SDL creates the parents too)
        if (*c == '/') { *c = 0; mkdir(p, 0777); *c = '/'; }
    return !mkdir(p, 0777) || errno == EEXIST;
}
bool SDL_RenamePath(const char *oldpath, const char *newpath) { return rename(oldpath, newpath) == 0; }

// ---- surfaces, the renderer, message boxes: none
bool SDL_ShowSimpleMessageBox(uint32_t flags, const char *title, const char *message, SDL_Window *window) {
    (void)flags, (void)window;
    ps5_logf("[ps5] message box: %s: %s\n", title ? title : "", message ? message : "");
    return true;
}
bool SDL_ShowMessageBox(const SDL_MessageBoxData *d, int *buttonid) {
    ps5_logf("[ps5] message box: %s: %s\n", d && d->title ? d->title : "", d && d->message ? d->message : "");
    if (buttonid) *buttonid = -1;  // (as closed without a choice)
    return false;
}
bool SDL_OpenURL(const char *url) { ps5_logf("[ps5] no web browser for %s\n", url ? url : ""); return false; }
bool SDL_SetClipboardText(const char *text) { (void)text; return false; }
bool SDL_RunOnMainThread(SDL_MainThreadCallback cb, void *userdata, bool wait) {
    (void)wait;  // shortcut: runs on the calling thread; only the clipboard request uses it, and that does nothing here
    cb(userdata);
    return true;
}
SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, SDL_PixelFormat f, void *p, int pitch) {
    (void)w, (void)h, (void)f, (void)p, (void)pitch;
    ps5_sdl_error("no SDL surfaces on the PS5");
    return NULL;
}
void SDL_DestroySurface(SDL_Surface *s) { (void)s; }
SDL_Surface *SDL_LoadPNG(const char *file) { (void)file; ps5_sdl_error("no SDL surfaces on the PS5"); return NULL; }
bool SDL_SavePNG(SDL_Surface *s, const char *file) { (void)s, (void)file; return false; }
bool SDL_SaveBMP(SDL_Surface *s, const char *file) { (void)s, (void)file; return false; }
bool SDL_SetWindowIcon(SDL_Window *w, SDL_Surface *s) { (void)w, (void)s; return false; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, const char *name) {
    (void)w, (void)name;
    ps5_sdl_error("no SDL renderer on the PS5");
    return NULL;
}
void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
SDL_Surface *SDL_RenderReadPixels(SDL_Renderer *r, const SDL_Rect *rect) { (void)r, (void)rect; return NULL; }
bool SDL_RenderPresent(SDL_Renderer *r) { (void)r; return false; }

// ---- joysticks: no virtual devices
SDL_Joystick *SDL_GetGamepadJoystick(SDL_Gamepad *g) { (void)g; return NULL; }
SDL_Joystick *SDL_OpenJoystick(SDL_JoystickID id) { (void)id; ps5_sdl_error("no SDL joysticks on the PS5"); return NULL; }
void SDL_CloseJoystick(SDL_Joystick *j) { (void)j; }
SDL_JoystickID SDL_AttachVirtualJoystick(const SDL_VirtualJoystickDesc *d) {
    (void)d;
    ps5_sdl_error("no virtual joysticks on the PS5");
    return 0;
}
bool SDL_DetachVirtualJoystick(SDL_JoystickID id) { (void)id; return false; }
bool SDL_IsJoystickVirtual(SDL_JoystickID id) { (void)id; return false; }
bool SDL_SetJoystickVirtualAxis(SDL_Joystick *j, int a, Sint16 v) { (void)j, (void)a, (void)v; return false; }
bool SDL_SetJoystickVirtualButton(SDL_Joystick *j, int b, bool d) { (void)j, (void)b, (void)d; return false; }
bool SDL_SendJoystickVirtualSensorData(SDL_Joystick *j, SDL_SensorType t, Uint64 ts, const float *d, int n) {
    (void)j, (void)t, (void)ts, (void)d, (void)n;
    return false;
}

// ---- HID devices: none
SDL_hid_device_info *SDL_hid_enumerate(unsigned short v, unsigned short p) { (void)v, (void)p; return NULL; }
void SDL_hid_free_enumeration(SDL_hid_device_info *d) { (void)d; }
SDL_hid_device *SDL_hid_open_path(const char *path) { (void)path; return NULL; }
int SDL_hid_close(SDL_hid_device *d) { (void)d; return 0; }
int SDL_hid_send_feature_report(SDL_hid_device *d, const unsigned char *b, size_t n) { (void)d, (void)b, (void)n; return -1; }
int SDL_hid_get_feature_report(SDL_hid_device *d, unsigned char *b, size_t n) { (void)d, (void)b, (void)n; return -1; }

// ---- the overlay menu's (runtime/ui/menu.mm): the TV as the one display, its mode the system's
void SDL_Log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
void SDL_LogWarn(int category, const char *fmt, ...) {
    (void)category;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
SDL_DisplayID *SDL_GetDisplays(int *count) {
    SDL_DisplayID *ids = calloc(2, sizeof *ids);  // (0-terminated, the caller's SDL_free)
    if (ids) ids[0] = SDL_GetPrimaryDisplay();
    if (count) *count = ids ? 1 : 0;
    return ids;
}
const char *SDL_GetDisplayName(SDL_DisplayID display) { (void)display; return "TV"; }
SDL_DisplayMode **SDL_GetFullscreenDisplayModes(SDL_DisplayID display, int *count) {
    (void)display;
    if (count) *count = 0;
    return calloc(1, sizeof(SDL_DisplayMode *));  // (none to choose: the system sets the TV's mode)
}
bool SDL_GetClosestFullscreenDisplayMode(SDL_DisplayID display, int w, int h, float refresh_rate,
                                         bool include_high_density_modes, SDL_DisplayMode *closest) {
    (void)display, (void)w, (void)h, (void)refresh_rate, (void)include_high_density_modes, (void)closest;
    return false;
}
SDL_Window *SDL_GetMouseFocus(void) { return SDL_GetKeyboardFocus(); }
float SDL_GetWindowPixelDensity(SDL_Window *window) { (void)window; return 1.0f; }
bool SDL_SetWindowFullscreen(SDL_Window *window, bool fullscreen) { (void)window, (void)fullscreen; return true; }
bool SDL_SetWindowFullscreenMode(SDL_Window *window, const SDL_DisplayMode *mode) { (void)window, (void)mode; return true; }
bool SDL_SetWindowPosition(SDL_Window *window, int x, int y) { (void)window, (void)x, (void)y; return true; }
bool SDL_SyncWindow(SDL_Window *window) { (void)window; return true; }
bool SDL_StartTextInput(SDL_Window *window) { (void)window; return true; }  // (the menu's own on-screen keyboard: ui/osk.mm)
bool SDL_StopTextInput(SDL_Window *window) { (void)window; return true; }
void SDL_ShowOpenFileDialog(SDL_DialogFileCallback callback, void *userdata, SDL_Window *window,
                            const SDL_DialogFileFilter *filters, int nfilters, const char *default_location,
                            bool allow_many) {
    (void)window, (void)filters, (void)nfilters, (void)default_location, (void)allow_many;
    fprintf(stderr, "[ps5] no file dialog on the PS5\n");
    static const char *const none[] = {NULL};
    if (callback) callback(userdata, none, -1);  // (an empty list: nothing picked)
}
