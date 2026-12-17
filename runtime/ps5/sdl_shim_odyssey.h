// The SDL calls Odyssey's runtime makes beyond Savage Wind's (sdl_shim.h). Threads, paths and timing are real
// (runtime/ps5/sdl_shim_odyssey.c); what the PS5 has no counterpart for (virtual joysticks, HID devices, SDL's renderer,
// surfaces, message boxes) answers "unavailable", which every caller already handles (SDL fails the same way when a
// driver is missing).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <string.h>
#include <immintrin.h>
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SDL_arraysize(a) (sizeof(a) / sizeof((a)[0]))
#define SDL_CPUPauseInstruction() _mm_pause()
void SDL_DelayNS(uint64_t ns);
const char *SDL_GetPlatform(void);
uint32_t SDL_WasInit(uint32_t flags);  // (runtime/ps5/audio.c: the AudioOut device's state)
const char *SDL_GetCurrentAudioDriver(void);
#define SDL_HINT_AUDIO_DRIVER "SDL_AUDIO_DRIVER"
#define SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN "SDL_WINDOW_ACTIVATE_WHEN_SHOWN"
#define SDL_PROP_WINDOW_WIN32_HWND_POINTER "SDL.window.win32.hwnd"
#define SDL_INIT_JOYSTICK 0x00000200u

// ---- threads (pthreads)
typedef struct SDL_Thread SDL_Thread;
typedef int (SDLCALL *SDL_ThreadFunction)(void *data);
typedef enum { SDL_THREAD_PRIORITY_LOW, SDL_THREAD_PRIORITY_NORMAL, SDL_THREAD_PRIORITY_HIGH,
               SDL_THREAD_PRIORITY_TIME_CRITICAL } SDL_ThreadPriority;
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction fn, const char *name, void *data);
void SDL_WaitThread(SDL_Thread *thread, int *status);
void SDL_DetachThread(SDL_Thread *thread);
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority);

// ---- paths
typedef enum { SDL_PATHTYPE_NONE, SDL_PATHTYPE_FILE, SDL_PATHTYPE_DIRECTORY, SDL_PATHTYPE_OTHER } SDL_PathType;
typedef int64_t SDL_Time;
typedef struct { SDL_PathType type; uint64_t size; SDL_Time create_time, modify_time, access_time; } SDL_PathInfo;
bool SDL_GetPathInfo(const char *path, SDL_PathInfo *info);
bool SDL_CreateDirectory(const char *path);
bool SDL_RenamePath(const char *oldpath, const char *newpath);

// ---- the window (the display plane, runtime/ps5/window.c)
typedef uint32_t SDL_WindowID;
#define SDL_EVENT_WINDOW_CLOSE_REQUESTED 0x210
void SDL_HideWindow(SDL_Window *window);
void SDL_DestroyWindow(SDL_Window *window);
bool SDL_SetWindowSize(SDL_Window *window, int w, int h);
SDL_WindowID SDL_GetWindowID(SDL_Window *window);
SDL_Window *SDL_GetWindowFromID(SDL_WindowID id);
SDL_Window *SDL_GetKeyboardFocus(void);
bool SDL_GetWindowRelativeMouseMode(SDL_Window *window);
SDL_DisplayID SDL_GetDisplayForWindow(SDL_Window *window);
const SDL_DisplayMode *SDL_GetCurrentDisplayMode(SDL_DisplayID display);
void *SDL_GetPointerProperty(SDL_PropertiesID props, const char *name, void *default_value);
#define SDL_MESSAGEBOX_ERROR 0x10u
#define SDL_malloc malloc
#define SDL_free_odyssey free
bool SDL_OpenURL(const char *url);
bool SDL_SetClipboardText(const char *text);
typedef void (SDLCALL *SDL_MainThreadCallback)(void *userdata);
bool SDL_RunOnMainThread(SDL_MainThreadCallback callback, void *userdata, bool wait_complete);
#define SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT 0x1u
#define SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT 0x2u
#define SDL_MESSAGEBOX_WARNING 0x20u
#define SDL_MESSAGEBOX_INFORMATION 0x40u
typedef struct { uint32_t flags; int buttonID; const char *text; } SDL_MessageBoxButtonData;
typedef struct { uint32_t flags; SDL_Window *window; const char *title, *message; int numbuttons;
                 const SDL_MessageBoxButtonData *buttons; const void *colorScheme; } SDL_MessageBoxData;
bool SDL_ShowMessageBox(const SDL_MessageBoxData *data, int *buttonid);
bool SDL_ShowSimpleMessageBox(uint32_t flags, const char *title, const char *message, SDL_Window *window);

// ---- surfaces and the renderer: none (screenshots and the window icon are skipped)
typedef uint32_t SDL_PixelFormat;
#define SDL_PIXELFORMAT_ABGR8888 0x16762004u
typedef struct SDL_Surface { uint32_t flags; SDL_PixelFormat format; int w, h, pitch; void *pixels; int refcount;
                             void *reserved; } SDL_Surface;
typedef struct SDL_Renderer SDL_Renderer;
SDL_Surface *SDL_CreateSurfaceFrom(int w, int h, SDL_PixelFormat format, void *pixels, int pitch);
void SDL_DestroySurface(SDL_Surface *surface);
SDL_Surface *SDL_LoadPNG(const char *file);
bool SDL_SavePNG(SDL_Surface *surface, const char *file);
bool SDL_SaveBMP(SDL_Surface *surface, const char *file);
bool SDL_SetWindowIcon(SDL_Window *window, SDL_Surface *icon);
SDL_Renderer *SDL_CreateRenderer(SDL_Window *window, const char *name);
void SDL_DestroyRenderer(SDL_Renderer *renderer);
SDL_Surface *SDL_RenderReadPixels(SDL_Renderer *renderer, const SDL_Rect *rect);
bool SDL_RenderPresent(SDL_Renderer *renderer);

// ---- gamepads beyond the one DualSense's basics (runtime/ps5/input.c)
typedef struct { Uint8 data[16]; } SDL_GUID;
typedef enum { SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN, SDL_GAMEPAD_BUTTON_LABEL_A, SDL_GAMEPAD_BUTTON_LABEL_B,
               SDL_GAMEPAD_BUTTON_LABEL_X, SDL_GAMEPAD_BUTTON_LABEL_Y, SDL_GAMEPAD_BUTTON_LABEL_CROSS,
               SDL_GAMEPAD_BUTTON_LABEL_CIRCLE, SDL_GAMEPAD_BUTTON_LABEL_SQUARE, SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE
} SDL_GamepadButtonLabel;
typedef enum { SDL_JOYSTICK_CONNECTION_INVALID = -1, SDL_JOYSTICK_CONNECTION_UNKNOWN, SDL_JOYSTICK_CONNECTION_WIRED,
               SDL_JOYSTICK_CONNECTION_WIRELESS } SDL_JoystickConnectionState;
bool SDL_GamepadConnected(SDL_Gamepad *gamepad);
SDL_Gamepad *SDL_GetGamepadFromID(SDL_JoystickID id);
const char *SDL_GetGamepadNameForID(SDL_JoystickID id);
SDL_GamepadButtonLabel SDL_GetGamepadButtonLabel(SDL_Gamepad *gamepad, SDL_GamepadButton button);
SDL_JoystickConnectionState SDL_GetGamepadConnectionState(SDL_Gamepad *gamepad);
SDL_GUID SDL_GetGamepadGUIDForID(SDL_JoystickID id);
const char *SDL_GetGamepadPath(SDL_Gamepad *gamepad);
const char *SDL_GetGamepadPathForID(SDL_JoystickID id);
Uint16 SDL_GetGamepadVendor(SDL_Gamepad *gamepad);
Uint16 SDL_GetGamepadVendorForID(SDL_JoystickID id);
Uint16 SDL_GetGamepadProduct(SDL_Gamepad *gamepad);
Uint16 SDL_GetGamepadProductForID(SDL_JoystickID id);
const char *SDL_GetGamepadSerial(SDL_Gamepad *gamepad);
Uint64 SDL_GetGamepadSteamHandle(SDL_Gamepad *gamepad);
bool SDL_SetGamepadPlayerIndex(SDL_Gamepad *gamepad, int player_index);

// ---- joysticks: no virtual devices on the PS5
typedef struct SDL_Joystick SDL_Joystick;
typedef enum { SDL_JOYSTICK_TYPE_UNKNOWN, SDL_JOYSTICK_TYPE_GAMEPAD } SDL_JoystickType;
typedef struct { SDL_SensorType type; float rate; } SDL_VirtualJoystickSensorDesc;
typedef struct {
    Uint32 version;
    Uint16 type, padding, vendor_id, product_id, naxes, nbuttons, nballs, nhats, ntouchpads, nsensors, padding2[2];
    Uint32 button_mask, axis_mask;
    const char *name;
    const void *touchpads;
    const SDL_VirtualJoystickSensorDesc *sensors;
    void *userdata;
    void *callbacks[8];  // (Update ... Cleanup: never called here)
} SDL_VirtualJoystickDesc;
#define SDL_INIT_INTERFACE(iface) do { memset((iface), 0, sizeof(*(iface))); (iface)->version = sizeof(*(iface)); } while (0)
SDL_Joystick *SDL_GetGamepadJoystick(SDL_Gamepad *gamepad);
SDL_Joystick *SDL_OpenJoystick(SDL_JoystickID id);
void SDL_CloseJoystick(SDL_Joystick *joystick);
SDL_JoystickID SDL_AttachVirtualJoystick(const SDL_VirtualJoystickDesc *desc);
bool SDL_DetachVirtualJoystick(SDL_JoystickID id);
bool SDL_IsJoystickVirtual(SDL_JoystickID id);
bool SDL_SetJoystickVirtualAxis(SDL_Joystick *joystick, int axis, Sint16 value);
bool SDL_SetJoystickVirtualButton(SDL_Joystick *joystick, int button, bool down);
bool SDL_SendJoystickVirtualSensorData(SDL_Joystick *joystick, SDL_SensorType type, Uint64 sensor_timestamp,
                                       const float *data, int num_values);

// ---- HID devices: none
typedef struct SDL_hid_device SDL_hid_device;
typedef struct SDL_hid_device_info {
    char *path;
    unsigned short vendor_id, product_id;
    wchar_t *serial_number;
    unsigned short release_number;
    wchar_t *manufacturer_string, *product_string;
    unsigned short usage_page, usage;
    int interface_number, interface_class, interface_subclass, interface_protocol, bus_type;
    struct SDL_hid_device_info *next;
} SDL_hid_device_info;
SDL_hid_device_info *SDL_hid_enumerate(unsigned short vendor_id, unsigned short product_id);
void SDL_hid_free_enumeration(SDL_hid_device_info *devs);
SDL_hid_device *SDL_hid_open_path(const char *path);
int SDL_hid_close(SDL_hid_device *dev);
int SDL_hid_send_feature_report(SDL_hid_device *dev, const unsigned char *data, size_t length);
int SDL_hid_get_feature_report(SDL_hid_device *dev, unsigned char *data, size_t length);

#ifdef __cplusplus
}

#endif

// ---- the overlay menu's (runtime/ui/menu.mm): one display, the TV, whose mode the system sets - no fullscreen or
// window placement, no file dialogs (the menu's "pick a file" rows answer that none was picked); logging to stderr
#ifdef __cplusplus
extern "C" {
#endif
#define SDL_WINDOWPOS_CENTERED_DISPLAY(x) (0x2FFF0000u | (x))
enum { SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_CATEGORY_ERROR, SDL_LOG_CATEGORY_ASSERT, SDL_LOG_CATEGORY_SYSTEM,
       SDL_LOG_CATEGORY_AUDIO, SDL_LOG_CATEGORY_VIDEO };
void SDL_Log(const char *fmt, ...);
void SDL_LogWarn(int category, const char *fmt, ...);
SDL_DisplayID *SDL_GetDisplays(int *count);
const char *SDL_GetDisplayName(SDL_DisplayID display);
SDL_DisplayMode **SDL_GetFullscreenDisplayModes(SDL_DisplayID display, int *count);
bool SDL_GetClosestFullscreenDisplayMode(SDL_DisplayID display, int w, int h, float refresh_rate,
                                         bool include_high_density_modes, SDL_DisplayMode *closest);
SDL_Window *SDL_GetMouseFocus(void);
float SDL_GetWindowPixelDensity(SDL_Window *window);
bool SDL_SetWindowFullscreen(SDL_Window *window, bool fullscreen);
bool SDL_SetWindowFullscreenMode(SDL_Window *window, const SDL_DisplayMode *mode);
bool SDL_SetWindowPosition(SDL_Window *window, int x, int y);
bool SDL_SyncWindow(SDL_Window *window);
bool SDL_StartTextInput(SDL_Window *window);
bool SDL_StopTextInput(SDL_Window *window);
typedef struct { const char *name, *pattern; } SDL_DialogFileFilter;
typedef void (*SDL_DialogFileCallback)(void *userdata, const char *const *filelist, int filter);
void SDL_ShowOpenFileDialog(SDL_DialogFileCallback callback, void *userdata, SDL_Window *window,
                            const SDL_DialogFileFilter *filters, int nfilters, const char *default_location,
                            bool allow_many);
#ifdef __cplusplus
}
#endif

