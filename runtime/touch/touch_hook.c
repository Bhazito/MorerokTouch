// Touch controls: the port's side (see touch_hook.h).
#include "touch_hook.h"

#include <math.h>
#include <string.h>

#include "actions.h"
#include "config.h"
#include "hle/itembar.h"
#include "hle/mousecam.h"
#include "overlay.h"
#include "platform.h"
#include "rt.h"
#include "touch_glue.h"
#include "touch_imgui.h"

#define CAM_FULL_SPEED 1500.0f  // counts a second at full right stick, as the mouse's (host_input.c MOUSE_FULL_SPEED)

static SDL_Mutex *g_lock;
static TouchUi *g_ui;
static bool g_tried;
static bool g_touch_last;    // the touch screen was the last thing used
static bool g_blocked;       // a game menu's pointer or a text entry has the input (the last update's)
static bool g_menu;          // the settings menu is open: the controls are its few buttons
static int g_ctl_fingers;    // fingers down on a control (the settings menu: their touch-mouse is not a click)
static uint64_t g_ctl_ns;    // when a control's finger last came or went
static bool g_visible;       // what the last update decided (paint reads it)
static char g_path[1024];
static uint64_t g_last_ns;

void touch_glue_lock(void) { if (g_lock) SDL_LockMutex(g_lock); }
void touch_glue_unlock(void) { if (g_lock) SDL_UnlockMutex(g_lock); }
TouchUi *touch_glue_ui(void) { return g_ui; }
bool touch_glue_save_nolock(void) { return g_ui && g_path[0] && touch_ui_save(g_ui, g_path); }
bool touch_glue_visible(void) {
    touch_glue_lock();
    bool v = g_visible && g_ui && !touch_ui_hidden(g_ui);
    touch_glue_unlock();
    return v;
}

static void init_once(void) {
    if (g_tried) return;
    g_tried = true;
    g_lock = SDL_CreateMutex();
    g_ui = touch_ui_new();
    if (!g_ui || !g_lock) return;
    config_path(g_path, sizeof g_path);
    char *slash = strrchr(g_path, '/');
    char *back = strrchr(g_path, '\\');
    if (back > slash) slash = back;
    snprintf(slash ? slash + 1 : g_path, sizeof g_path - (slash ? (size_t)(slash + 1 - g_path) : 0), "touch.ini");
    touch_ui_load(g_ui, g_path);
    int n = 0;
    SDL_TouchID *t = SDL_GetTouchDevices(&n);
    SDL_free(t);
    g_touch_last = n > 0;  // (a screen that can be touched: the controls show until a controller or key says otherwise)
}

// Haptics: the phone's own vibrator (SDL's haptic subsystem on Android has it as one device).
static void buzz(int presses) {
#ifdef __ANDROID__
    static bool tried;
    static SDL_Haptic *vib;
    if (!tried) {
        tried = true;
        if (SDL_InitSubSystem(SDL_INIT_HAPTIC)) {
            int n = 0;
            SDL_HapticID *ids = SDL_GetHaptics(&n);
            for (int i = 0; i < n && !vib; i++) {
                SDL_Haptic *h = SDL_OpenHaptic(ids[i]);
                if (h && SDL_InitHapticRumble(h)) vib = h;
                else if (h) SDL_CloseHaptic(h);
            }
            SDL_free(ids);
        }
    }
    if (vib && presses > 0) SDL_PlayHapticRumble(vib, 0.45f, 18);
#else
    (void)presses;
#endif
}

bool touch_hook_event(const SDL_Event *e) {
    init_once();
    if (!g_ui) return false;
    switch (e->type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: g_touch_last = false; return false;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gaxis.value > 16000 || e->gaxis.value < -16000) g_touch_last = false;
        return false;
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat) g_touch_last = false;
        return false;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.which != SDL_TOUCH_MOUSEID) g_touch_last = false;
        // fall through
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_MOTION: {
        SDL_MouseID who = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.which : e->button.which;
        if (who != SDL_TOUCH_MOUSEID) return false;
        // a finger's own mouse: the controls own it while they are in play (the menus still take it as a pointer)
        touch_glue_lock();
        bool mine = touch_ui_active(g_ui);
        touch_glue_unlock();
        // (in the settings menu only a finger on a button is the controls': the rest is the menu's pointer)
        if (mine && g_menu) mine = g_ctl_fingers > 0 || plat_now_ns() - g_ctl_ns < 150000000ull;
        return mine;
    }
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        SDL_Window *w = ui_window();
        if (!w || e->tfinger.windowID != SDL_GetWindowID(w)) return false;
        int ev = e->type == SDL_EVENT_FINGER_DOWN ? TEV_DOWN : e->type == SDL_EVENT_FINGER_MOTION ? TEV_MOVE
                 : e->type == SDL_EVENT_FINGER_UP ? TEV_UP : TEV_CANCEL;
        if (ev == TEV_DOWN) g_touch_last = true;
        touch_glue_lock();
        bool mine = touch_ui_finger(g_ui, ev, (int64_t)e->tfinger.fingerID, e->tfinger.x, e->tfinger.y, plat_now_ns());
        touch_glue_unlock();
        if (mine && g_menu) {
            if (ev == TEV_DOWN) g_ctl_fingers++;
            else if ((ev == TEV_UP || ev == TEV_CANCEL) && g_ctl_fingers > 0) g_ctl_fingers--;
            g_ctl_ns = plat_now_ns();
        }
        return mine;
    }
    default: return false;
    }
}

void touch_hook_update(bool blocked, uint64_t *b, int *lx, int *ly, int *rx, int *ry) {
    init_once();
    if (!g_ui) return;
    g_blocked = blocked;
    uint64_t now = plat_now_ns();
    float dt = g_last_ns ? (float)(now - g_last_ns) * 1e-9f : 0.016f;
    g_last_ns = now;
    if (dt < 0.001f) dt = 0.001f;
    if (dt > 0.1f) dt = 0.1f;

    TouchOut o;
    bool gear = false;
    touch_glue_lock();
    const TouchPrefs *p = touch_ui_prefs(g_ui);
    // The settings menu keeps a few of the buttons (the d-pad, A B X Y, L R, Plus Minus) to move in it and change values. Not
    // while the Touch controls window is open: it is the menu's own, with the hunt's layout shown behind for editing.
    bool menu = overlay_menu_open() && !touch_imgui_is_open();
    bool want = p->enabled && (!p->enabled_auto || g_touch_last) && !g_blocked && (menu || !overlay_menu_open());
    if (menu != g_menu) g_ctl_fingers = 0;
    g_menu = menu;
    touch_ui_set_menu(g_ui, menu);
    touch_ui_set_active(g_ui, want);
    g_visible = want;
    touch_ui_poll(g_ui, now, &o);
    if (!p->haptics) o.haptics = 0;
    touch_glue_unlock();
    if (!want) return;

    *b |= o.buttons;
    *lx += o.lx, *ly += o.ly;
    if (mousecam_active()) {
        if (o.cam_dx != 0 || o.cam_dy != 0) mousecam_add(o.cam_dx, o.cam_dy);
    } else {  // (the town, a cutscene's free look...: the right stick, as the mouse does)
        *rx += (int)fmaxf(-32767.0f, fminf(32767.0f, o.cam_dx / dt / CAM_FULL_SPEED * 32767.0f));
        *ry += (int)fmaxf(-32767.0f, fminf(32767.0f, -o.cam_dy / dt / CAM_FULL_SPEED * 32767.0f));
    }
    if (o.item_steps) itembar_scroll(o.item_steps);
    if (o.haptics) buzz(o.haptics);
    gear = o.open_settings;
    if (gear) overlay_toggle_settings();
}
