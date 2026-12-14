#include "touch.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Switch button bits, as runtime/hle/input.h numbers them (tests/test_touch.c checks the ones it uses).
#define SB(n) (1ull << (n))
enum { SB_A = 0, SB_B, SB_X, SB_Y, SB_LSTICK, SB_RSTICK, SB_L, SB_R, SB_ZL, SB_ZR, SB_PLUS, SB_MINUS, SB_LEFT, SB_UP, SB_RIGHT, SB_DOWN };

#define MAX_FINGERS 10
#define LONG_PRESS_NS 700000000ull
#define CAM_COUNTS_PER_HEIGHT 560.0f  // a swipe across the whole height, at cam_sens 1
#define STICK_DEAD 0.08f              // of the stick's radius

enum { ROLE_NONE, ROLE_BUTTON, ROLE_STICK, ROLE_CAMERA };

typedef struct {
    bool used;
    int64_t id;
    int role;
    int first, cur;          // the controls under the thumb: where it landed, where it is now (-1 none)
    float x, y, sx, sy, lx, ly;
    uint64_t t0;
    bool moved, fired;       // moved: left the spot it landed on; fired: its long press already did its work
} Finger;

struct TouchUi {
    TouchPrefs prefs;
    TouchSkin skin;
    int w, h;
    float u;                 // one unit: 1% of the height
    TouchCtl ctl[TID_COUNT];
    bool shown[TID_COUNT];
    const TouchCtl *vis[TID_COUNT];
    int nvis;
    float scx, scy, sR;      // the stick's resting centre and radius
    float cx, cy;            // where it is now (a floating stick moves)
    float hx, hy, hr;        // the run lock's handle
    float kx, ky;            // the thumb on the stick
    Finger f[MAX_FINGERS];
    bool down[TID_COUNT], was[TID_COUNT], latched[TID_COUNT];
    bool locked, arming, hidden, active, menu;  // menu: the settings menu is open: the few buttons it takes
    float cam_dx, cam_dy;
    int item_steps, haptics;
    bool open_settings;
};

void touch_prefs_defaults(TouchPrefs *p) {
    memset(p, 0, sizeof *p);
    p->enabled = true, p->enabled_auto = true;
    p->layout = TLAYOUT_DIAMOND;
    p->cam_sens = 1.0f;
    p->slide = true;
    p->run_assist = true;
    p->walk_cap = 0.72f;
    p->game_deadzone = 0.39f;  // the game's own (hle/input: the left stick's 39 %)
    p->run_lock = true;
    p->long_hide = true;
    p->haptics = true;
    for (int i = 0; i < TID_COUNT; i++) p->sc[i] = 1.0f;
    p->hidden = 1u << TID_DUP | 1u << TID_DDOWN | 1u << TID_DLEFT | 1u << TID_DRIGHT | 1u << TID_L3 | 1u << TID_R3;
}

TouchUi *touch_ui_new(void) {
    TouchUi *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    touch_prefs_defaults(&t->prefs);
    touch_skin_preset(&t->skin, 0);
    t->w = 1280, t->h = 720, t->active = true;
    touch_ui_relayout(t);
    return t;
}
void touch_ui_free(TouchUi *t) { free(t); }
void touch_ui_set_menu(TouchUi *t, bool menu) {
    if (t->menu == menu) return;
    touch_ui_reset(t);
    t->menu = menu, t->hidden = false;
    touch_ui_relayout(t);
}
bool touch_ui_menu(const TouchUi *t) { return t->menu; }
TouchPrefs *touch_ui_prefs(TouchUi *t) { return &t->prefs; }
TouchSkin *touch_ui_skin(TouchUi *t) { return &t->skin; }

// ---- layout: written in units of 1 % of the height, for a right-handed player; left-handed mirrors the x

static void put(TouchUi *t, int id, int kind, int shape, float x, float y, float w, float h, uint64_t mask, const char *label,
                int glyph, bool accent) {
    float u = t->u, mx = t->prefs.left_handed ? (float)t->w / u - x : x, k = t->prefs.sc[id];
    TouchCtl *c = &t->ctl[id];
    c->id = id, c->kind = kind, c->shape = shape;
    c->w = w * k * u, c->h = h * k * u;
    c->x = (mx + t->prefs.ox[id]) * u, c->y = (y + t->prefs.oy[id]) * u;
    c->x = fminf(fmaxf(c->x, c->w / 2), (float)t->w - c->w / 2);  // (a moved or grown control never leaves the screen)
    c->y = fminf(fmaxf(c->y, c->h / 2), (float)t->h - c->h / 2);
    float ax = c->x / u - mx, ay = c->y / u - y;
    t->prefs.ox[id] = fabsf(ax) < 1e-3f ? 0.0f : ax, t->prefs.oy[id] = fabsf(ay) < 1e-3f ? 0.0f : ay;  // (what was applied, so a drag past the edge does not pile up)
    c->mask = mask, c->label = label, c->glyph = glyph, c->accent = accent;
}

// The menu's buttons: the d-pad and the face buttons for moving and changing values, the shoulders for the pages, Plus and
// Minus. Fixed places (the editor's offsets and sizes are for the hunt), mirrored for a left-handed player.
static const int menu_ids[] = {TID_DUP, TID_DDOWN, TID_DLEFT, TID_DRIGHT, TID_A, TID_B, TID_X, TID_Y, TID_L, TID_R, TID_PLUS, TID_MINUS};

static void layout_menu(TouchUi *t) {
    float s = t->skin.size, W = t->w / t->u;
    int shape = t->skin.shape;
    float ox[TID_COUNT], oy[TID_COUNT], sc[TID_COUNT];
    memcpy(ox, t->prefs.ox, sizeof ox), memcpy(oy, t->prefs.oy, sizeof oy), memcpy(sc, t->prefs.sc, sizeof sc);
    for (int i = 0; i < TID_COUNT; i++) t->prefs.ox[i] = t->prefs.oy[i] = 0.0f, t->prefs.sc[i] = 1.0f;
    float dd = 10.5f * s, dpx = 3.0f + 15.5f * s, dpy = 97.0f - 15.5f * s, bs = 10.0f * s;
    put(t, TID_DUP, TK_BUTTON, TSH_CIRCLE, dpx, dpy - dd, bs, bs, SB(SB_UP), NULL, TG_UP, false);
    put(t, TID_DDOWN, TK_BUTTON, TSH_CIRCLE, dpx, dpy + dd, bs, bs, SB(SB_DOWN), NULL, TG_DOWN, false);
    put(t, TID_DLEFT, TK_BUTTON, TSH_CIRCLE, dpx - dd, dpy, bs, bs, SB(SB_LEFT), NULL, TG_LEFT, false);
    put(t, TID_DRIGHT, TK_BUTTON, TSH_CIRCLE, dpx + dd, dpy, bs, bs, SB(SB_RIGHT), NULL, TG_RIGHT, false);
    float fd = 11.5f * s, fs = 12.0f * s, fx = W - 3.0f - 17.5f * s, fy = 97.0f - 17.5f * s;
    put(t, TID_X, TK_BUTTON, shape, fx, fy - fd, fs, fs, SB(SB_X), "X", TG_NONE, true);
    put(t, TID_A, TK_BUTTON, shape, fx + fd, fy, fs, fs, SB(SB_A), "A", TG_NONE, true);
    put(t, TID_B, TK_BUTTON, shape, fx, fy + fd, fs, fs, SB(SB_B), "B", TG_NONE, false);
    put(t, TID_Y, TK_BUTTON, shape, fx - fd, fy, fs, fs, SB(SB_Y), "Y", TG_NONE, false);
    put(t, TID_L, TK_BUTTON, TSH_PILL, dpx, dpy - 15.5f * s - 7.0f * s, 15.0f * s, 9.5f * s, SB(SB_L), "L", TG_NONE, false);
    put(t, TID_R, TK_BUTTON, TSH_PILL, fx, fy - 17.5f * s - 7.0f * s, 15.0f * s, 9.5f * s, SB(SB_R), "R", TG_NONE, false);
    put(t, TID_MINUS, TK_BUTTON, TSH_CIRCLE, W / 2 - 9.0f, 93.0f, 8.0f * s, 8.0f * s, SB(SB_MINUS), NULL, TG_MINUS, false);
    put(t, TID_PLUS, TK_BUTTON, TSH_CIRCLE, W / 2 + 9.0f, 93.0f, 8.0f * s, 8.0f * s, SB(SB_PLUS), NULL, TG_PLUS, false);
    memcpy(t->prefs.ox, ox, sizeof ox), memcpy(t->prefs.oy, oy, sizeof oy), memcpy(t->prefs.sc, sc, sizeof sc);
    t->scx = t->scy = t->cx = t->cy = -1000.0f;  // (no stick)
    t->sR = 1.0f, t->hx = t->hy = -1000.0f, t->hr = 1.0f;
    t->nvis = 0;
    memset(t->shown, 0, sizeof t->shown);
    for (unsigned i = 0; i < sizeof menu_ids / sizeof *menu_ids; i++) t->shown[menu_ids[i]] = true;
    for (int i = 0; i < TID_COUNT; i++)
        if (t->shown[i]) t->vis[t->nvis++] = &t->ctl[i];
}

void touch_ui_relayout(TouchUi *t) {
    float u = t->h / 100.0f, W = t->w / u, s = t->skin.size;
    t->u = u;
    int shape = t->skin.shape;
    float d, pvx, pvy;
    memset(t->ctl, 0, sizeof t->ctl);
    if (t->menu) {
        layout_menu(t);
        return;
    }

    float scx = 26.0f, scy = 73.0f;
    put(t, TID_STICK, TK_STICK, TSH_CIRCLE, scx, scy, 30.0f * s, 30.0f * s, 0, NULL, TG_NONE, false);
    t->sR = t->ctl[TID_STICK].w / 2;
    t->scx = t->ctl[TID_STICK].x, t->scy = t->ctl[TID_STICK].y;
    t->cx = t->scx, t->cy = t->scy;
    t->hr = 0.36f * t->sR;
    t->hx = t->scx, t->hy = t->scy - 1.9f * t->sR;

    if (t->prefs.layout == TLAYOUT_ARC) {  // (offsets from the thumb's resting place grow with the size; the place keeps clear of the edges)
        pvx = W - 3.5f - 30.0f * s, pvy = 96.5f - 28.5f * s;
        put(t, TID_X, TK_BUTTON, shape, pvx, pvy, 23.0f * s, 23.0f * s, SB(SB_X), "X", TG_NONE, true);
        put(t, TID_A, TK_BUTTON, shape, pvx + 20.5f * s, pvy - 8.5f * s, 19.0f * s, 19.0f * s, SB(SB_A), "A", TG_NONE, true);
        put(t, TID_B, TK_BUTTON, shape, pvx + 10.0f * s, pvy + 20.0f * s, 17.0f * s, 17.0f * s, SB(SB_B), "B", TG_NONE, false);
        put(t, TID_Y, TK_BUTTON, shape, pvx - 17.0f * s, pvy - 16.0f * s, 16.0f * s, 16.0f * s, SB(SB_Y), "Y", TG_NONE, false);
    } else {
        d = 14.0f * s, pvx = W - 3.5f - 22.5f * s, pvy = 96.5f - 22.5f * s;
        put(t, TID_X, TK_BUTTON, shape, pvx, pvy - d, 17.0f * s, 17.0f * s, SB(SB_X), "X", TG_NONE, true);
        put(t, TID_A, TK_BUTTON, shape, pvx + d, pvy, 17.0f * s, 17.0f * s, SB(SB_A), "A", TG_NONE, true);
        put(t, TID_B, TK_BUTTON, shape, pvx, pvy + d, 17.0f * s, 17.0f * s, SB(SB_B), "B", TG_NONE, false);
        put(t, TID_Y, TK_BUTTON, shape, pvx - d, pvy, 17.0f * s, 17.0f * s, SB(SB_Y), "Y", TG_NONE, false);
    }
    // (the shoulders sit down the edges: the game's own HUD takes the top corners - health and stamina left, the map right)
    put(t, TID_L, TK_BUTTON, TSH_PILL, 9.5f, 33.0f, 15.0f * s, 9.5f * s, SB(SB_L), "L", TG_NONE, false);
    put(t, TID_ZL, TK_BUTTON, TSH_PILL, 9.5f, 20.5f, 15.0f * s, 9.5f * s, SB(SB_ZL), "ZL", TG_NONE, false);
    put(t, TID_R, TK_BUTTON, TSH_PILL, W - 9.5f, 33.0f, 15.0f * s, 9.5f * s, SB(SB_R), "R", TG_NONE, false);
    put(t, TID_ZR, TK_BUTTON, TSH_PILL, W - 9.5f, 20.5f, 15.0f * s, 9.5f * s, SB(SB_ZR), "ZR", TG_NONE, false);
    put(t, TID_MINUS, TK_BUTTON, TSH_CIRCLE, W / 2 - 12.0f, 6.0f, 6.8f * s, 6.8f * s, SB(SB_MINUS), NULL, TG_MINUS, false);
    put(t, TID_PLUS, TK_BUTTON, TSH_CIRCLE, W / 2 + 12.0f, 6.0f, 6.8f * s, 6.8f * s, SB(SB_PLUS), NULL, TG_PLUS, false);
    put(t, TID_GEAR, TK_GEAR, TSH_CIRCLE, W / 2, 6.0f, 7.2f * s, 7.2f * s, 0, NULL, TG_GEAR, false);
    put(t, TID_ITEM_L, TK_ITEM, TSH_CIRCLE, W / 2 - 14.0f, 92.0f, 8.4f * s, 8.4f * s, 0, NULL, TG_LEFT, false);
    put(t, TID_ITEM_R, TK_ITEM, TSH_CIRCLE, W / 2 + 14.0f, 92.0f, 8.4f * s, 8.4f * s, 0, NULL, TG_RIGHT, false);
    float dpx = W / 2 - 30.0f, dpy = 70.0f, dd = 9.0f;
    put(t, TID_DUP, TK_BUTTON, TSH_CIRCLE, dpx, dpy - dd, 8.0f * s, 8.0f * s, SB(SB_UP), NULL, TG_UP, false);
    put(t, TID_DDOWN, TK_BUTTON, TSH_CIRCLE, dpx, dpy + dd, 8.0f * s, 8.0f * s, SB(SB_DOWN), NULL, TG_DOWN, false);
    put(t, TID_DLEFT, TK_BUTTON, TSH_CIRCLE, dpx - dd, dpy, 8.0f * s, 8.0f * s, SB(SB_LEFT), NULL, TG_LEFT, false);
    put(t, TID_DRIGHT, TK_BUTTON, TSH_CIRCLE, dpx + dd, dpy, 8.0f * s, 8.0f * s, SB(SB_RIGHT), NULL, TG_RIGHT, false);
    put(t, TID_L3, TK_BUTTON, TSH_CIRCLE, W / 2 - 26.0f, 90.0f, 7.0f * s, 7.0f * s, SB(SB_LSTICK), "L3", TG_NONE, false);
    put(t, TID_R3, TK_BUTTON, TSH_CIRCLE, W / 2 + 26.0f, 90.0f, 7.0f * s, 7.0f * s, SB(SB_RSTICK), "R3", TG_NONE, false);

    t->nvis = 0;
    for (int i = 0; i < TID_COUNT; i++) {
        t->shown[i] = !(t->prefs.hidden & (1u << i));
        if (t->shown[i]) t->vis[t->nvis++] = &t->ctl[i];
    }
}

void touch_ui_nudge(TouchUi *t, int id, float dx, float dy) {
    if (id < 0 || id >= TID_COUNT) return;
    t->prefs.ox[id] += dx / t->u, t->prefs.oy[id] += dy / t->u;
    touch_ui_relayout(t);
}
void touch_ui_set_scale(TouchUi *t, int id, float k) {
    if (id < 0 || id >= TID_COUNT) return;
    t->prefs.sc[id] = k < 0.5f ? 0.5f : k > 2.0f ? 2.0f : k;
    touch_ui_relayout(t);
}
void touch_ui_reset_layout(TouchUi *t) {
    for (int i = 0; i < TID_COUNT; i++) t->prefs.ox[i] = t->prefs.oy[i] = 0.0f, t->prefs.sc[i] = 1.0f;
    touch_ui_relayout(t);
}
const TouchCtl *touch_ui_find(const TouchUi *t, int id) { return id >= 0 && id < TID_COUNT && t->shown[id] ? &t->ctl[id] : NULL; }

void touch_ui_resize(TouchUi *t, int w, int h) {
    if (w <= 0 || h <= 0) return;
    t->w = w, t->h = h;
    touch_ui_relayout(t);
}

int touch_ui_count(const TouchUi *t) { return t->nvis; }
const TouchCtl *touch_ui_control(const TouchUi *t, int i) { return i >= 0 && i < t->nvis ? t->vis[i] : NULL; }

// ---- hit tests

// Signed distance from (px, py) to a rounded box centred on (cx, cy): < 0 inside.
static float box_dist(float px, float py, float cx, float cy, float hw, float hh, float rad) {
    float qx = fabsf(px - cx) - (hw - rad), qy = fabsf(py - cy) - (hh - rad);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - rad;
}

static float ctl_dist(const TouchCtl *c, float x, float y) {
    if (c->shape == TSH_PILL) return box_dist(x, y, c->x, c->y, c->w / 2, c->h / 2, c->h / 2);
    return hypotf(x - c->x, y - c->y) - c->w / 2;
}

// The button under a point (the nearest within its slop), -1 none.
static int hit_button(const TouchUi *t, float x, float y) {
    float slop = 1.5f * t->u, best = slop;
    int found = -1;
    for (int i = 0; i < t->nvis; i++) {
        const TouchCtl *c = t->vis[i];
        if (c->kind == TK_STICK) continue;
        float d = ctl_dist(c, x, y);
        if (d <= best) best = d, found = c->id;
    }
    return found;
}

static bool in_stick_zone(const TouchUi *t, float x, float y) {
    if (!t->shown[TID_STICK]) return false;
    if (hypotf(x - t->scx, y - t->scy) <= t->sR * 1.45f) return true;
    if (t->prefs.run_lock && hypotf(x - t->hx, y - t->hy) <= t->hr * 1.6f) return true;
    return false;
}

static bool in_float_zone(const TouchUi *t, float x, float y) {
    if (!t->prefs.floating_stick || !t->shown[TID_STICK]) return false;
    bool ok = t->prefs.left_handed ? x > t->w * 0.5f : x < t->w * 0.5f;  // (the stick's half of the screen)
    return ok && y > t->h * 0.28f;
}

// ---- fingers

static Finger *find(TouchUi *t, int64_t id) {
    for (int i = 0; i < MAX_FINGERS; i++)
        if (t->f[i].used && t->f[i].id == id) return &t->f[i];
    return NULL;
}

static Finger *stick_finger(TouchUi *t) {
    for (int i = 0; i < MAX_FINGERS; i++)
        if (t->f[i].used && t->f[i].role == ROLE_STICK) return &t->f[i];
    return NULL;
}

static void stick_to(TouchUi *t, Finger *f) {
    float dx = f->x - t->cx, dy = f->y - t->cy, len = hypotf(dx, dy), k = len > t->sR * 1.3f ? t->sR * 1.3f / len : 1.0f;
    t->kx = dx * k, t->ky = dy * k;
    t->arming = t->prefs.run_lock && hypotf(f->x - t->hx, f->y - t->hy) <= t->hr * 1.6f;
}

static void press_haptic(TouchUi *t) {
    if (t->prefs.haptics) t->haptics++;
}

static void cancel_lock_on_attack(TouchUi *t, uint64_t mask) {
    if (t->locked && (mask & (SB(SB_X) | SB(SB_A) | SB(SB_Y)))) t->locked = false;
}

static void release_all(TouchUi *t) {
    memset(t->f, 0, sizeof t->f);
    memset(t->down, 0, sizeof t->down);
    t->arming = false;
    t->kx = t->ky = 0;
    t->cx = t->scx, t->cy = t->scy;
}

void touch_ui_reset(TouchUi *t);
void touch_ui_set_active(TouchUi *t, bool active) {
    if (t->active && !active) touch_ui_reset(t);
    t->active = active;
}
bool touch_ui_active(const TouchUi *t) { return t->active && t->prefs.enabled; }
void touch_ui_take_camera(TouchUi *t, float *dx, float *dy) {
    *dx = t->cam_dx, *dy = t->cam_dy;
    t->cam_dx = t->cam_dy = 0;
}

void touch_ui_reset(TouchUi *t) {
    release_all(t);
    memset(t->latched, 0, sizeof t->latched);
    t->locked = false;
}

bool touch_ui_finger(TouchUi *t, int ev, int64_t id, float nx, float ny, uint64_t now) {
    if (!touch_ui_active(t)) return false;
    float x = nx * t->w, y = ny * t->h;
    Finger *f = find(t, id);
    if (ev == TEV_DOWN) {
        if (f) f->used = false;  // (a down for a finger we still hold: the up was lost)
        for (int i = 0; i < MAX_FINGERS && !f; i++)
            if (!t->f[i].used) f = &t->f[i];
        if (!f) return !t->menu;
        memset(f, 0, sizeof *f);
        f->used = true, f->id = id, f->x = f->sx = f->lx = x, f->y = f->sy = f->ly = y, f->t0 = now;
        f->first = f->cur = -1;
        if (t->hidden) {  // (only a long press brings them back)
            f->role = ROLE_CAMERA;
            return true;
        }
        int c = hit_button(t, x, y);
        if (t->menu && c < 0) {  // (the menu's own pointer, the finger as a mouse, takes it)
            f->used = false;
            return false;
        }
        if (c >= 0) {
            const TouchCtl *k = &t->ctl[c];
            f->role = ROLE_BUTTON, f->first = f->cur = c;
            if (k->kind == TK_GEAR) t->open_settings = true;
            else if (k->kind == TK_ITEM) t->item_steps += k->glyph == TG_LEFT ? -1 : 1;
            if (!t->menu && (t->prefs.hold & (1u << c))) t->latched[c] = !t->latched[c];
            cancel_lock_on_attack(t, k->mask);
            press_haptic(t);
        } else if (!stick_finger(t) && (in_stick_zone(t, x, y) || in_float_zone(t, x, y))) {
            f->role = ROLE_STICK;
            t->locked = false;
            if (!in_stick_zone(t, x, y)) {  // a floating stick lands under the thumb, kept clear of the screen's edge
                float m = t->sR * 1.1f;
                t->cx = x < m ? m : x > t->w - m ? t->w - m : x;
                t->cy = y < m ? m : y > t->h - m ? t->h - m : y;
            }
            stick_to(t, f);
            press_haptic(t);
        } else {
            f->role = t->prefs.cam_right_only && x < t->w * 0.5f ? ROLE_NONE : ROLE_CAMERA;
        }
        return true;
    }
    if (!f) return t->prefs.enabled && !t->menu;
    if (ev == TEV_MOVE) {
        f->x = x, f->y = y;
        if (!f->moved && hypotf(x - f->sx, y - f->sy) > 1.8f * t->u) f->moved = true;
        if (f->role == ROLE_BUTTON && t->prefs.slide) f->cur = hit_button(t, x, y);
        else if (f->role == ROLE_STICK) stick_to(t, f);
        else if (f->role == ROLE_CAMERA && !t->hidden) {
            float k = t->prefs.cam_sens * CAM_COUNTS_PER_HEIGHT / (float)t->h;
            t->cam_dx += (x - f->lx) * k, t->cam_dy += (y - f->ly) * k;
        }
        f->lx = x, f->ly = y;
        return true;
    }
    // up / cancel
    if (f->role == ROLE_STICK) {
        if (ev == TEV_UP && t->arming && t->prefs.run_lock) t->locked = true;
        t->arming = false;
        t->kx = t->ky = 0;
        t->cx = t->scx, t->cy = t->scy;
    }
    f->used = false;
    return true;
}

bool touch_ui_any_finger(const TouchUi *t) { return touch_ui_fingers(t) > 0; }
int touch_ui_fingers(const TouchUi *t) {
    int n = 0;
    for (int i = 0; i < MAX_FINGERS; i++) n += t->f[i].used;
    return n;
}

// ---- output

static void stick_out(const TouchUi *t, const Finger *f, int32_t *lx, int32_t *ly) {
    float dx = f->x - t->cx, dy = f->y - t->cy, len = hypotf(dx, dy), n = len / t->sR;
    if (t->arming) {  // on the padlock: it is the run it will lock, shown by going full forward
        *lx = 0, *ly = 32767;
        return;
    }
    if (n < STICK_DEAD || len < 0.001f) return;
    float v = (n - STICK_DEAD) / (1.0f - STICK_DEAD), m;
    if (t->prefs.run_assist) {
        float cap = t->prefs.walk_cap;
        m = v <= 1.0f ? v * cap : cap + (1.0f - cap) * fminf((v - 1.0f) / 0.30f, 1.0f);
    } else {
        m = fminf(v, 1.0f);
    }
    float gd = t->prefs.game_deadzone;
    m = gd + (1.0f - gd) * m;
    *lx = (int32_t)lroundf(dx / len * m * 32767.0f), *ly = (int32_t)lroundf(-dy / len * m * 32767.0f);
}

void touch_ui_poll(TouchUi *t, uint64_t now, TouchOut *o) {
    memset(o, 0, sizeof *o);
    if (!touch_ui_active(t)) return;
    for (int i = 0; i < MAX_FINGERS; i++) {  // a finger held still on empty ground: hide, or bring back, the controls
        Finger *f = &t->f[i];
        if (!f->used || f->fired || f->moved || (f->role != ROLE_CAMERA && f->role != ROLE_NONE)) continue;
        if (!t->menu && t->prefs.long_hide && now - f->t0 >= LONG_PRESS_NS) {
            f->fired = true;
            bool was_hidden = t->hidden;
            t->hidden = !t->hidden;
            if (!was_hidden) {
                for (int j = 0; j < MAX_FINGERS; j++)
                    if (&t->f[j] != f) t->f[j].used = false;
                memset(t->down, 0, sizeof t->down);
                t->arming = false, t->kx = t->ky = 0, t->cx = t->scx, t->cy = t->scy;
            }
            press_haptic(t);
        }
    }
    bool now_down[TID_COUNT] = {false};
    if (!t->hidden) {
        for (int i = 0; i < MAX_FINGERS; i++) {
            const Finger *f = &t->f[i];
            if (!f->used || f->role != ROLE_BUTTON) continue;
            if (f->first >= 0) now_down[f->first] = true;
            if (f->cur >= 0) now_down[f->cur] = true;
        }
        for (int i = 0; i < TID_COUNT; i++)
            if (!t->menu && (t->prefs.hold & (1u << i))) now_down[i] = t->latched[i];  // (a held button: only the latch)
    }
    for (int i = 0; i < TID_COUNT; i++) {
        if (now_down[i] && !t->was[i] && t->ctl[i].kind == TK_BUTTON) cancel_lock_on_attack(t, t->ctl[i].mask);
        t->was[i] = t->down[i] = now_down[i];
    }
    if (!t->hidden) {
        for (int i = 0; i < TID_COUNT; i++)
            if (t->down[i] && t->shown[i] && t->ctl[i].kind == TK_BUTTON) o->buttons |= t->ctl[i].mask;
        const Finger *sf = NULL;
        for (int i = 0; i < MAX_FINGERS; i++)
            if (t->f[i].used && t->f[i].role == ROLE_STICK) sf = &t->f[i];
        if (sf) stick_out(t, sf, &o->lx, &o->ly);
        else if (t->locked && t->prefs.run_lock) o->lx = 0, o->ly = 32767;
    }
    o->cam_dx = t->cam_dx, o->cam_dy = t->cam_dy;
    o->item_steps = t->item_steps, o->haptics = t->haptics, o->open_settings = t->open_settings;
    t->cam_dx = t->cam_dy = 0, t->item_steps = t->haptics = 0, t->open_settings = false;
}

bool touch_ui_is_down(const TouchUi *t, int id) { return id >= 0 && id < TID_COUNT && t->down[id]; }
bool touch_ui_hidden(const TouchUi *t) { return t->hidden; }
bool touch_ui_locked(const TouchUi *t) { return t->locked; }
void touch_ui_stick_geometry(const TouchUi *t, float *cx, float *cy, float *r, float *kx, float *ky, float *hx, float *hy,
                             float *hr, bool *arming) {
    *cx = t->cx, *cy = t->cy, *r = t->sR, *kx = t->kx, *ky = t->ky, *hx = t->hx, *hy = t->hy, *hr = t->hr, *arming = t->arming;
}

// ---- painting

static TColor alpha(const TouchSkin *s, TColor c, float k) {
    float a = (float)(c & 0xff) * s->opacity * k;
    a = a < 0 ? 0 : a > 255 ? 255 : a;
    return (c & 0xffffff00u) | (uint32_t)(a + 0.5f);
}

static void glyph(const TouchPainter *p, int g, float x, float y, float r, TColor col, float sw) {
    float pts[40];
    switch (g) {
    case TG_PLUS:
        pts[0] = x - r * 0.5f, pts[1] = y, pts[2] = x + r * 0.5f, pts[3] = y;
        p->poly(p->ud, pts, 2, 0, col, sw, false);
        pts[0] = x, pts[1] = y - r * 0.5f, pts[2] = x, pts[3] = y + r * 0.5f;
        p->poly(p->ud, pts, 2, 0, col, sw, false);
        break;
    case TG_MINUS:
        pts[0] = x - r * 0.5f, pts[1] = y, pts[2] = x + r * 0.5f, pts[3] = y;
        p->poly(p->ud, pts, 2, 0, col, sw, false);
        break;
    case TG_LEFT: case TG_RIGHT: case TG_UP: case TG_DOWN: {  // a chevron
        float dx = g == TG_LEFT ? -1 : g == TG_RIGHT ? 1 : 0, dy = g == TG_UP ? -1 : g == TG_DOWN ? 1 : 0;
        float px = -dy, py = dx;  // across
        pts[0] = x - dx * r * 0.22f + px * r * 0.5f + dx * 0.0f, pts[1] = y - dy * r * 0.22f + py * r * 0.5f;
        pts[2] = x + dx * r * 0.34f, pts[3] = y + dy * r * 0.34f;
        pts[4] = x - dx * r * 0.22f - px * r * 0.5f, pts[5] = y - dy * r * 0.22f - py * r * 0.5f;
        if (dx != 0) pts[0] = x - dx * r * 0.22f, pts[1] = y - r * 0.5f, pts[4] = x - dx * r * 0.22f, pts[5] = y + r * 0.5f;
        p->poly(p->ud, pts, 3, 0, col, sw, false);
        break;
    }
    case TG_GEAR:
        p->circle(p->ud, x, y, r * 0.30f, 0, col, sw);
        for (int i = 0; i < 8; i++) {
            float a = (float)i * 0.785398f, c = cosf(a), s = sinf(a);
            pts[0] = x + c * r * 0.46f, pts[1] = y + s * r * 0.46f, pts[2] = x + c * r * 0.64f, pts[3] = y + s * r * 0.64f;
            p->poly(p->ud, pts, 2, 0, col, sw * 1.15f, false);
        }
        p->circle(p->ud, x, y, r * 0.46f, 0, col, sw);
        break;
    default: break;
    }
}

static void lock_glyph(const TouchPainter *p, float x, float y, float r, TColor col, float sw, bool open) {
    p->rrect(p->ud, x, y + r * 0.22f, r * 1.0f, r * 0.78f, r * 0.14f, col, 0, 0);
    float pts[24];
    int n = 0;
    for (int i = 0; i <= 8; i++) {  // the shackle: a half circle over the body
        float a = 3.14159265f * (float)i / 8.0f;
        pts[n++] = x - cosf(a) * r * 0.32f + (open ? r * 0.26f : 0.0f), pts[n++] = y - r * 0.12f - sinf(a) * r * 0.40f;
    }
    pts[2 * 8 + 1] = y - r * 0.12f + (open ? -r * 0.10f : 0.0f);
    p->poly(p->ud, pts, 9, 0, col, sw * 1.3f, false);
}

static void paint_button(const TouchUi *t, const TouchPainter *p, const TouchCtl *c) {
    const TouchSkin *s = &t->skin;
    float u = t->u, sw = fmaxf(s->stroke * u, 1.0f);
    bool down = t->down[c->id];
    float k = down ? s->pressed_scale : 1.0f, w = c->w * k, h = c->h * k, r = w / 2;
    TColor fill = s->c[c->accent ? (down ? TS_ACCENT_DOWN : TS_ACCENT) : (down ? TS_FILL_DOWN : TS_FILL)];
    TColor line = s->c[down ? TS_STROKE_DOWN : TS_STROKE];
    TColor ink = s->c[c->accent && !down ? TS_ACCENT_GLYPH : down ? TS_GLYPH_DOWN : TS_GLYPH];
    if (c->accent && down) ink = s->c[TS_ACCENT_GLYPH];
    float so = 0.45f * u;
    if (c->shape == TSH_PILL) {
        p->rrect(p->ud, c->x, c->y + so, w, h, h / 2, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
        p->rrect(p->ud, c->x, c->y, w, h, h / 2, alpha(s, fill, 1), alpha(s, line, 1), sw);
        if (s->rings) p->rrect(p->ud, c->x, c->y, w - 1.6f * u, h - 1.6f * u, (h - 1.6f * u) / 2, 0, alpha(s, line, 0.35f), sw * 0.6f);
    } else if (s->shape == TSH_DIAMOND && c->kind == TK_BUTTON && c->w > 12.0f * u) {
        float q = r * 1.12f, xy[8] = {c->x, c->y - q, c->x + q, c->y, c->x, c->y + q, c->x - q, c->y};
        float sh[8] = {c->x, c->y - q + so, c->x + q, c->y + so, c->x, c->y + q + so, c->x - q, c->y + so};
        p->poly(p->ud, sh, 4, alpha(s, s->c[TS_SHADOW], 1), 0, 0, true);
        p->poly(p->ud, xy, 4, alpha(s, fill, 1), alpha(s, line, 1), sw, true);
        if (s->rings) {
            float q2 = q * 0.78f, in[8] = {c->x, c->y - q2, c->x + q2, c->y, c->x, c->y + q2, c->x - q2, c->y};
            p->poly(p->ud, in, 4, 0, alpha(s, line, 0.35f), sw * 0.6f, true);
        }
    } else if (s->shape == TSH_ROUNDED && c->kind == TK_BUTTON && c->w > 12.0f * u) {
        p->rrect(p->ud, c->x, c->y + so, w, h, w * 0.32f, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
        p->rrect(p->ud, c->x, c->y, w, h, w * 0.32f, alpha(s, fill, 1), alpha(s, line, 1), sw);
        if (s->rings) p->rrect(p->ud, c->x, c->y, w - 1.8f * u, h - 1.8f * u, (w - 1.8f * u) * 0.32f, 0, alpha(s, line, 0.35f), sw * 0.6f);
    } else {
        p->circle(p->ud, c->x, c->y + so, r + 0.2f * u, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
        p->circle(p->ud, c->x, c->y, r, alpha(s, fill, 1), alpha(s, line, 1), sw);
        if (s->rings && c->w > 9.0f * u) p->circle(p->ud, c->x, c->y, r - 0.9f * u, 0, alpha(s, line, 0.35f), sw * 0.6f);
    }
    if (down && c->accent) p->circle(p->ud, c->x, c->y, r * 1.1f + 0.5f * u, 0, alpha(s, s->c[TS_ACCENT], 0.45f), sw);
    if (c->label) {
        float size = (c->shape == TSH_PILL ? h * 0.52f : strlen(c->label) > 1 ? w * 0.42f : w * 0.52f) * s->glyph_scale;
        p->text(p->ud, c->x, c->y, size, c->label, alpha(s, ink, 1));
    } else if (c->glyph) {
        glyph(p, c->glyph, c->x, c->y, r, alpha(s, ink, 1), fmaxf(sw * 1.4f, 1.4f));
    }
}

static void paint_stick(const TouchUi *t, const TouchPainter *p) {
    const TouchSkin *s = &t->skin;
    float u = t->u, sw = fmaxf(s->stroke * u, 1.0f), R = t->sR;
    bool active = stick_finger((TouchUi *)t) != NULL;
    p->circle(p->ud, t->cx, t->cy + 0.5f * u, R * 1.02f, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
    p->circle(p->ud, t->cx, t->cy, R * 1.3f, 0, alpha(s, s->c[TS_STICK_RING], active ? 1.0f : 0.7f), sw * 0.8f);  // the run ring
    p->circle(p->ud, t->cx, t->cy, R, alpha(s, s->c[TS_STICK_BASE], 1), alpha(s, s->c[TS_STROKE], 0.9f), sw);
    for (int i = 0; i < 4; i++) {  // four ticks at the compass points
        float a = (float)i * 1.570796f, c = cosf(a), sn = sinf(a), pts[4] = {t->cx + c * R * 0.72f, t->cy + sn * R * 0.72f, t->cx + c * R * 0.88f, t->cy + sn * R * 0.88f};
        p->poly(p->ud, pts, 2, 0, alpha(s, s->c[TS_STICK_RING], 0.9f), sw, false);
    }
    float kr = R * 0.42f;
    float kx = t->cx + t->kx * 1.0f, ky = t->cy + t->ky * 1.0f;
    p->circle(p->ud, kx, ky + 0.4f * u, kr, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
    p->circle(p->ud, kx, ky, kr, alpha(s, s->c[TS_STICK_KNOB], 1), alpha(s, s->c[TS_STROKE], 1), sw);
    if (s->rings) p->circle(p->ud, kx, ky, kr * 0.62f, 0, alpha(s, s->c[TS_STROKE], 0.35f), sw * 0.6f);
    if (t->prefs.run_lock) {  // the run lock: a padlock above the stick, lit while the thumb is on it or it holds
        bool on = t->arming || t->locked;
        TColor body = s->c[on ? TS_LOCK_ON : TS_LOCK];
        p->circle(p->ud, t->hx, t->hy + 0.4f * u, t->hr, alpha(s, s->c[TS_SHADOW], 1), 0, 0);
        p->circle(p->ud, t->hx, t->hy, t->hr * (on ? 1.12f : 1.0f), alpha(s, on ? alpha(s, body, 0.3f) : body, 1), alpha(s, on ? body : s->c[TS_STROKE], 1), sw);
        lock_glyph(p, t->hx, t->hy, t->hr * 0.62f, alpha(s, on ? s->c[TS_LOCK_ON] : s->c[TS_GLYPH], 1), fmaxf(sw, 1.2f), !on);
        if (t->locked) {  // a chevron over the stick: the hunter runs on its own
            float pts[6] = {t->cx - R * 0.22f, t->cy - R * 0.02f, t->cx, t->cy - R * 0.24f, t->cx + R * 0.22f, t->cy - R * 0.02f};
            p->poly(p->ud, pts, 3, 0, alpha(s, s->c[TS_LOCK_ON], 1), sw * 2.0f, false);
        }
    }
}

static void paint_all(const TouchUi *t, const TouchPainter *p) {
    if (t->shown[TID_STICK] && !t->menu) paint_stick(t, p);
    for (int i = 0; i < t->nvis; i++)
        if (t->vis[i]->kind != TK_STICK) paint_button(t, p, t->vis[i]);
}
void touch_ui_paint(const TouchUi *t, const TouchPainter *p) {
    if (touch_ui_active(t) && !t->hidden) paint_all(t, p);
}
void touch_ui_paint_preview(const TouchUi *t, const TouchPainter *p) { paint_all(t, p); }

// ---- touch.ini

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = 0;
    return s;
}

static const struct { const char *name; int id; } id_names[] = {
    {"stick", TID_STICK}, {"a", TID_A}, {"b", TID_B}, {"x", TID_X}, {"y", TID_Y}, {"l", TID_L}, {"r", TID_R}, {"zl", TID_ZL},
    {"zr", TID_ZR}, {"plus", TID_PLUS}, {"minus", TID_MINUS}, {"dup", TID_DUP}, {"ddown", TID_DDOWN}, {"dleft", TID_DLEFT},
    {"dright", TID_DRIGHT}, {"l3", TID_L3}, {"r3", TID_R3}, {"gear", TID_GEAR}, {"item_left", TID_ITEM_L}, {"item_right", TID_ITEM_R},
};

static bool same_word(const char *a, const char *b) {  // (case-insensitive; strcasecmp is not on every platform)
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return !*a && !*b;
}

static uint32_t parse_ids(const char *v) {  // "a, b, zl"
    uint32_t m = 0;
    char buf[160];
    snprintf(buf, sizeof buf, "%s", v);
    for (char *tok = strtok(buf, ", \t"); tok; tok = strtok(NULL, ", \t"))
        for (size_t i = 0; i < sizeof id_names / sizeof *id_names; i++)
            if (same_word(tok, id_names[i].name)) m |= 1u << id_names[i].id;
    return m;
}

static void write_ids(FILE *f, const char *key, uint32_t mask) {
    fprintf(f, "%s =", key);
    bool first = true;
    for (size_t i = 0; i < sizeof id_names / sizeof *id_names; i++)
        if (mask & (1u << id_names[i].id)) fprintf(f, "%s %s", first ? "" : ",", id_names[i].name), first = false;
    fprintf(f, "\n");
}

static float fclampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static bool truthy(const char *v) { return atoi(v) != 0 || !strncmp(v, "on", 2) || !strncmp(v, "true", 4) || !strncmp(v, "yes", 3); }

static void prefs_set(TouchPrefs *p, const char *k, const char *v);
static void prefs_set(TouchPrefs *p, const char *k, const char *v) {
    if (!strcmp(k, "enabled")) {
        p->enabled_auto = !strncmp(v, "auto", 4);
        p->enabled = p->enabled_auto || truthy(v);
    }
    else if (!strcmp(k, "left_handed")) p->left_handed = truthy(v);
    else if (!strcmp(k, "layout")) p->layout = !strncmp(v, "arc", 3) ? TLAYOUT_ARC : TLAYOUT_DIAMOND;
    else if (!strcmp(k, "camera_sensitivity")) p->cam_sens = fclampf((float)atof(v), 0.3f, 3.0f);
    else if (!strcmp(k, "camera_right_half_only")) p->cam_right_only = truthy(v);
    else if (!strcmp(k, "floating_stick")) p->floating_stick = truthy(v);
    else if (!strcmp(k, "slide_between_buttons")) p->slide = truthy(v);
    else if (!strcmp(k, "run_assist")) p->run_assist = truthy(v);
    else if (!strcmp(k, "walk_cap")) p->walk_cap = fclampf((float)atof(v), 0.4f, 0.95f);
    else if (!strcmp(k, "game_deadzone")) p->game_deadzone = fclampf((float)atof(v), 0.0f, 0.6f);
    else if (!strcmp(k, "run_lock")) p->run_lock = truthy(v);
    else if (!strcmp(k, "long_press_hides")) p->long_hide = truthy(v);
    else if (!strcmp(k, "haptics")) p->haptics = truthy(v);
    else if (!strcmp(k, "hidden")) p->hidden = parse_ids(v);
    else if (!strcmp(k, "hold")) p->hold = parse_ids(v);
    else if (!strncmp(k, "layout_", 7)) {  // layout_<control> = dx, dy, scale  (units of 1 % of the height)
        for (size_t i = 0; i < sizeof id_names / sizeof *id_names; i++)
            if (same_word(k + 7, id_names[i].name)) {
                float dx = 0, dy = 0, sc = 1;
                if (sscanf(v, "%f , %f , %f", &dx, &dy, &sc) >= 2) {
                    int id = id_names[i].id;
                    p->ox[id] = fclampf(dx, -200.0f, 200.0f), p->oy[id] = fclampf(dy, -100.0f, 100.0f), p->sc[id] = fclampf(sc, 0.5f, 2.0f);
                }
            }
    }
}

void touch_ui_load(TouchUi *t, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    int section = 0;  // 1 touch, 2 skin
    while (fgets(line, sizeof line, f)) {
        char *l = trim(line);
        if (!*l || *l == ';' || *l == '#') continue;
        if (*l == '[') {
            section = !strncmp(l, "[touch]", 7) ? 1 : !strncmp(l, "[skin]", 6) ? 2 : 0;
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        if (section == 1) prefs_set(&t->prefs, k, v);
        else if (section == 2) touch_skin_set(&t->skin, k, v);
    }
    fclose(f);
    touch_ui_relayout(t);
}

bool touch_ui_save(const TouchUi *t, const char *path) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return false;
    const TouchPrefs *p = &t->prefs;
    fprintf(f, "; Touch controls. Edit here or in the settings menu (F1, Controls, Touch controls).\n[touch]\n");
    fprintf(f, "enabled = %s\nleft_handed = %d\nlayout = %s\ncamera_sensitivity = %.2f\ncamera_right_half_only = %d\n", p->enabled_auto ? "auto" : p->enabled ? "1" : "0",
            p->left_handed, p->layout == TLAYOUT_ARC ? "arc" : "diamond", p->cam_sens, p->cam_right_only);
    fprintf(f, "floating_stick = %d\nslide_between_buttons = %d\nrun_assist = %d\nwalk_cap = %.2f\ngame_deadzone = %.2f\n", p->floating_stick,
            p->slide, p->run_assist, p->walk_cap, p->game_deadzone);
    fprintf(f, "run_lock = %d\nlong_press_hides = %d\nhaptics = %d\n", p->run_lock, p->long_hide, p->haptics);
    write_ids(f, "hidden", p->hidden);
    write_ids(f, "hold", p->hold);
    for (size_t i = 0; i < sizeof id_names / sizeof *id_names; i++) {
        int id = id_names[i].id;
        if (fabsf(p->ox[id]) >= 0.005f || fabsf(p->oy[id]) >= 0.005f || fabsf(p->sc[id] - 1.0f) >= 0.005f)
            fprintf(f, "layout_%s = %.2f, %.2f, %.2f\n", id_names[i].name, p->ox[id], p->oy[id], p->sc[id]);
    }
    fprintf(f, "\n[skin]\n");
    touch_skin_write(&t->skin, f);
    bool ok = fflush(f) == 0 && !ferror(f);
    ok = fclose(f) == 0 && ok;
    if (!ok) return remove(tmp), false;
    remove(path);  // (rename over an existing file fails on Windows)
    return rename(tmp, path) == 0;
}
