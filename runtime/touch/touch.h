// Touch controls for the hunt: a fixed movement stick with a run lock, the face and shoulder buttons, the camera under any
// free finger, and a skin that paints them (runtime/touch/touch_skin.h). Plain C and independent of SDL and ImGui, so the
// whole behaviour is tested by tests/test_touch.c; the three places it meets the port are listed in docs/FORK.md.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "touch_skin.h"

#ifdef __cplusplus
extern "C" {
#endif

// Controls, in the order they are hit-tested and painted. The ids are bits of TouchPrefs.hidden / hold.
enum {
    TID_STICK, TID_A, TID_B, TID_X, TID_Y, TID_L, TID_R, TID_ZL, TID_ZR, TID_PLUS, TID_MINUS,
    TID_DUP, TID_DDOWN, TID_DLEFT, TID_DRIGHT, TID_L3, TID_R3, TID_GEAR, TID_ITEM_L, TID_ITEM_R, TID_COUNT
};
enum { TLAYOUT_DIAMOND, TLAYOUT_ARC, TLAYOUTS };  // the face buttons: the controller's diamond, or a thumb's arc for hunting

typedef struct {
    bool enabled;          // on (false: off)
    bool enabled_auto;     // on only while the touch screen was the last thing used (a controller or keyboard hides them)
    bool left_handed;      // the clusters swap sides
    int layout;            // TLAYOUT_*
    float cam_sens;        // 0.3 .. 3: the camera's turn per swipe
    bool cam_right_only;   // the camera only turns from the right half
    bool floating_stick;   // the stick appears where the left thumb lands
    bool slide;            // a thumb sliding from a button onto another keeps both (R then X is R + X)
    bool run_assist;       // inside the stick walks, past its edge runs
    float walk_cap;        // 0.4 .. 0.95: how far inside the stick goes (run_assist)
    float game_deadzone;   // 0 .. 0.6: the game ignores a tilt below this; the stick starts above it
    bool run_lock;         // slide up onto the padlock and lift: the hunter keeps running
    bool long_hide;        // a finger held still on an empty spot hides the controls, and again brings them back
    bool haptics;          // a short buzz on each press
    uint32_t hidden;       // bit TID_x: not shown
    uint32_t hold;         // bit TID_x: a tap holds it down, the next tap lets it go
    float ox[TID_COUNT], oy[TID_COUNT];  // each control moved by this many units (1 % of the height) from its place
    float sc[TID_COUNT];                 // each control's own size, on top of the skin's: 0.5 .. 2
} TouchPrefs;

typedef struct {
    int id;
    int kind;               // TK_*
    int shape;              // TSH_* for the face buttons, TSH_PILL for the shoulders
    float x, y, w, h;       // centre and size, in pixels
    uint64_t mask;          // Switch button bits it presses
    const char *label;      // text, or NULL
    int glyph;              // TG_*
    bool accent;            // painted with the skin's accent
} TouchCtl;

typedef struct {
    uint64_t buttons;       // Switch button bits (runtime/hle/input.h)
    int32_t lx, ly;         // -32767 .. 32767, y up
    float cam_dx, cam_dy;   // mouse counts the camera should turn since the last poll
    int item_steps;         // the item bar: < 0 left, > 0 right
    int haptics;            // presses since the last poll
    bool open_settings;     // the gear was tapped
} TouchOut;

typedef struct TouchUi TouchUi;
TouchUi *touch_ui_new(void);
void touch_ui_free(TouchUi *t);

TouchPrefs *touch_ui_prefs(TouchUi *t);
TouchSkin *touch_ui_skin(TouchUi *t);
void touch_prefs_defaults(TouchPrefs *p);
void touch_ui_relayout(TouchUi *t);  // after the prefs or the skin's size changed
// The layout editor: move a control by pixels / set its size; the control stays on the screen. Both relayout.
void touch_ui_nudge(TouchUi *t, int id, float dx_px, float dy_px);
void touch_ui_set_scale(TouchUi *t, int id, float scale);
void touch_ui_reset_layout(TouchUi *t);  // every control back to its place and size
const TouchCtl *touch_ui_find(const TouchUi *t, int id);  // a visible control by id, NULL if hidden

// The window's size in pixels; call on start and whenever it changes.
void touch_ui_resize(TouchUi *t, int w, int h);
// A finger: ev 0 down, 1 motion, 2 up, 3 cancelled; x, y in 0..1 of the window. Returns true when the finger belongs to a
// control or the camera (the port then keeps its own touch-as-mouse out of it).
enum { TEV_DOWN, TEV_MOVE, TEV_UP, TEV_CANCEL };
bool touch_ui_finger(TouchUi *t, int ev, int64_t id, float x, float y, uint64_t now_ns);
// Once a frame: what the fingers press now. Releases fingers that vanished without an up (focus lost): touch_ui_reset.
void touch_ui_poll(TouchUi *t, uint64_t now_ns, TouchOut *out);
void touch_ui_reset(TouchUi *t);
// The port says whether the controls are in play (no menu open, touch the last input): false lets every finger go.
void touch_ui_set_active(TouchUi *t, bool active);
bool touch_ui_active(const TouchUi *t);
// The settings menu is open: only its buttons are shown (the d-pad, A B X Y, L R, Plus and Minus, in places of their own);
// a finger on one presses it, a finger anywhere else is left to the menu's pointer (touch_ui_finger returns false).
void touch_ui_set_menu(TouchUi *t, bool menu);
bool touch_ui_menu(const TouchUi *t);
// The camera's turn so far, taken at once (the port feeds it to the mouse look); a poll gives the rest.
void touch_ui_take_camera(TouchUi *t, float *dx, float *dy);

// The state the painter and the tests look at.
int touch_ui_count(const TouchUi *t);                      // the visible controls
const TouchCtl *touch_ui_control(const TouchUi *t, int i);  // the i-th of them, NULL out of range
bool touch_ui_is_down(const TouchUi *t, int id);
bool touch_ui_hidden(const TouchUi *t);       // hidden by a long press
bool touch_ui_locked(const TouchUi *t);       // the run lock holds
void touch_ui_stick_geometry(const TouchUi *t, float *cx, float *cy, float *r, float *kx, float *ky, float *hx, float *hy, float *hr, bool *arming);
bool touch_ui_any_finger(const TouchUi *t);
int touch_ui_fingers(const TouchUi *t);

// Painting: the port gives a painter that draws in window pixels (alpha already applied).
typedef struct TouchPainter {
    void *ud;
    void (*circle)(void *ud, float x, float y, float r, TColor fill, TColor stroke, float sw);  // alpha 0: none
    void (*rrect)(void *ud, float x, float y, float w, float h, float rad, TColor fill, TColor stroke, float sw);  // x, y: centre
    void (*poly)(void *ud, const float *xy, int n, TColor fill, TColor stroke, float sw, bool closed);
    void (*text)(void *ud, float x, float y, float size, const char *s, TColor col);  // centred on x, y
} TouchPainter;
void touch_ui_paint(const TouchUi *t, const TouchPainter *p);
void touch_ui_paint_preview(const TouchUi *t, const TouchPainter *p);  // also while off, hidden or not in play (the editor)

// touch.ini: [touch] the prefs, [skin] the skin. A missing file leaves the defaults; the writer returns false on an error.
void touch_ui_load(TouchUi *t, const char *path);
bool touch_ui_save(const TouchUi *t, const char *path);

enum { TG_NONE, TG_GEAR, TG_PLUS, TG_MINUS, TG_LEFT, TG_RIGHT, TG_UP, TG_DOWN };
enum { TK_STICK, TK_BUTTON, TK_ITEM, TK_GEAR };
#define TSH_PILL 100

#ifdef __cplusplus
}
#endif
