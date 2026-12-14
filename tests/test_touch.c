// Touch controls (runtime/touch): layout on every screen shape, the stick, the run lock, buttons, camera, saving.
//   cc -std=c11 -O2 -Iruntime/touch tests/test_touch.c runtime/touch/touch.c runtime/touch/touch_skin.c -lm -o test-touch
//   ./test-touch            run the checks
//   ./test-touch --svg DIR  also paint every skin and layout to DIR/*.svg (a picture to look at)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "touch.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) CHECK(fabs((double)(a) - (double)(b)) <= (e))

#define SB(n) (1ull << (n))
enum { A = 0, B, X, Y, LS, RS, L, R, ZL, ZR, PLUS, MINUS, LEFT, UP, RIGHT, DOWN };  // runtime/hle/input.h's order

static const uint64_t MS = 1000000ull;

static TouchUi *mk(int w, int h) {
    TouchUi *t = touch_ui_new();
    touch_ui_resize(t, w, h);
    return t;
}
static const TouchCtl *get(TouchUi *t, int id) {
    for (int i = 0; i < touch_ui_count(t); i++)
        if (touch_ui_control(t, i)->id == id) return touch_ui_control(t, i);
    return NULL;
}

// (the engine takes 0..1 of the window: these helpers take pixels)
static int W_, H_;
static void down(TouchUi *t, int64_t id, float px, float py, uint64_t at) { touch_ui_finger(t, TEV_DOWN, id, px / W_, py / H_, at); }
static void move(TouchUi *t, int64_t id, float px, float py, uint64_t at) { touch_ui_finger(t, TEV_MOVE, id, px / W_, py / H_, at); }
static void up(TouchUi *t, int64_t id, float px, float py, uint64_t at) { touch_ui_finger(t, TEV_UP, id, px / W_, py / H_, at); }
static TouchOut poll(TouchUi *t, uint64_t at) {
    TouchOut o;
    touch_ui_poll(t, at, &o);
    return o;
}
static TouchUi *mkwh(int w, int h) {
    W_ = w, H_ = h;
    return mk(w, h);
}

// ---- layout: nothing overlaps, nothing leaves the screen, on every shape of screen

static float rr_dist(float px, float py, float cx, float cy, float hw, float hh, float rad) {
    float qx = fabsf(px - cx) - (hw - rad), qy = fabsf(py - cy) - (hh - rad);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - rad;
}
// Do two controls' shapes overlap? Circles by radii; a pill is sampled against the other shape.
static bool overlap(const TouchCtl *a, const TouchCtl *b) {
    bool pa = a->shape == 100, pb = b->shape == 100;
    if (!pa && !pb) return hypotf(a->x - b->x, a->y - b->y) < a->w / 2 + b->w / 2 - 0.01f;
    if (pa && pb) return fabsf(a->x - b->x) < (a->w + b->w) / 2 && fabsf(a->y - b->y) < (a->h + b->h) / 2;
    const TouchCtl *p = pa ? a : b, *c = pa ? b : a;
    return rr_dist(c->x, c->y, p->x, p->y, p->w / 2, p->h / 2, p->h / 2) < c->w / 2 - 0.01f;
}

static void check_layout(int w, int h, int layout, float size, bool lefty, bool everything) {
    TouchUi *t = mkwh(w, h);
    TouchPrefs *p = touch_ui_prefs(t);
    p->layout = layout, p->left_handed = lefty;
    if (everything) p->hidden = 0;
    touch_ui_skin(t)->size = size;
    touch_ui_relayout(t);
    int n = touch_ui_count(t);
    float gx, gy, gr, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &gx, &gy, &gr, &kx, &ky, &hx, &hy, &hr, &arm);
    TouchCtl stickc = {.id = 99, .shape = 0, .x = gx, .y = gy, .w = gr * 2, .h = gr * 2};
    TouchCtl handle = {.id = 98, .shape = 0, .x = hx, .y = hy, .w = hr * 2, .h = hr * 2};
    for (int i = 0; i < n; i++) {
        const TouchCtl *c = touch_ui_control(t, i);
        if (c->kind == TK_STICK) continue;
        float hw = c->w / 2, hh = c->h / 2;
        bool inside = c->x - hw >= -0.5f && c->x + hw <= w + 0.5f && c->y - hh >= -0.5f && c->y + hh <= h + 0.5f;
        if (!inside) printf("  off screen: ctl %d at %dx%d layout %d size %.1f\n", c->id, w, h, layout, size);
        CHECK(inside);
        if (overlap(c, &stickc) || overlap(c, &handle)) printf("  touches the stick: ctl %d at %dx%d layout %d size %.1f\n", c->id, w, h, layout, size);
        CHECK(!overlap(c, &stickc) && !overlap(c, &handle));
        for (int j = i + 1; j < n; j++) {
            const TouchCtl *d = touch_ui_control(t, j);
            if (d->kind == TK_STICK) continue;
            if (overlap(c, d)) printf("  overlap: ctl %d and %d at %dx%d layout %d size %.1f\n", c->id, d->id, w, h, layout, size);
            CHECK(!overlap(c, d));
        }
    }
    CHECK(!overlap(&stickc, &handle));
    touch_ui_free(t);
}

static void test_layout(void) {
    int shapes[][2] = {{1280, 720}, {1600, 720}, {960, 720}, {2400, 1080}, {1680, 720}};
    for (unsigned s = 0; s < sizeof shapes / sizeof *shapes; s++)
        for (int layout = 0; layout < TLAYOUTS; layout++)
            for (int lefty = 0; lefty < 2; lefty++) {
                check_layout(shapes[s][0], shapes[s][1], layout, 1.0f, lefty, false);
                check_layout(shapes[s][0], shapes[s][1], layout, 1.2f, lefty, false);
                check_layout(shapes[s][0], shapes[s][1], layout, 0.7f, lefty, false);
            }
    check_layout(1600, 720, TLAYOUT_DIAMOND, 1.0f, false, true);  // (with the d-pad and the stick clicks shown)
    check_layout(1600, 720, TLAYOUT_ARC, 1.0f, false, true);
}

// ---- behaviour

static void test_buttons(void) {
    TouchUi *t = mkwh(1600, 720);
    const TouchCtl *x = get(t, TID_X), *a = get(t, TID_A), *b = get(t, TID_B);
    down(t, 1, x->x, x->y, 0);
    TouchOut o = poll(t, 1 * MS);
    CHECK(o.buttons == SB(X));
    CHECK(o.haptics == 1);
    down(t, 2, a->x, a->y, 2 * MS);  // a second thumb
    o = poll(t, 3 * MS);
    CHECK(o.buttons == (SB(X) | SB(A)));
    up(t, 1, x->x, x->y, 4 * MS);
    o = poll(t, 5 * MS);
    CHECK(o.buttons == SB(A));
    up(t, 2, a->x, a->y, 6 * MS);
    CHECK(poll(t, 7 * MS).buttons == 0);

    // sliding: R then onto X is R + X; back on R alone; off everything keeps the first
    const TouchCtl *r = get(t, TID_R);
    down(t, 3, r->x, r->y, 10 * MS);
    CHECK(poll(t, 11 * MS).buttons == SB(R));
    move(t, 3, x->x, x->y, 12 * MS);
    CHECK(poll(t, 13 * MS).buttons == (SB(R) | SB(X)));
    move(t, 3, r->x, r->y, 14 * MS);
    CHECK(poll(t, 15 * MS).buttons == SB(R));
    move(t, 3, x->x - 200, x->y + 40, 16 * MS);  // (empty ground)
    CHECK(poll(t, 17 * MS).buttons == SB(R));
    up(t, 3, r->x, r->y, 18 * MS);
    CHECK(poll(t, 19 * MS).buttons == 0);
    TouchPrefs *p = touch_ui_prefs(t);
    p->slide = false;
    down(t, 4, r->x, r->y, 20 * MS);
    move(t, 4, b->x, b->y, 21 * MS);
    CHECK(poll(t, 22 * MS).buttons == SB(R));  // (no sliding: it stays on R)
    up(t, 4, 0, 0, 23 * MS);
    p->slide = true;

    // a held button: a tap holds it, the next tap lets go
    p->hold = 1u << TID_B;
    down(t, 5, b->x, b->y, 30 * MS);
    up(t, 5, b->x, b->y, 31 * MS);
    CHECK(poll(t, 32 * MS).buttons == SB(B));
    down(t, 5, b->x, b->y, 33 * MS);
    up(t, 5, b->x, b->y, 34 * MS);
    CHECK(poll(t, 35 * MS).buttons == 0);
    p->hold = 0;

    // the gear and the item arrows act once, on touch
    const TouchCtl *gear = get(t, TID_GEAR), *il = get(t, TID_ITEM_L), *ir = get(t, TID_ITEM_R);
    down(t, 6, gear->x, gear->y, 40 * MS);
    o = poll(t, 41 * MS);
    CHECK(o.open_settings && o.buttons == 0);
    up(t, 6, gear->x, gear->y, 42 * MS);
    CHECK(!poll(t, 43 * MS).open_settings);
    down(t, 7, il->x, il->y, 50 * MS);
    down(t, 8, ir->x, ir->y, 51 * MS);
    down(t, 9, ir->x, ir->y, 52 * MS);
    CHECK(poll(t, 53 * MS).item_steps == 1);  // (-1 + 1 + 1)
    touch_ui_free(t);
}

static void test_stick_and_lock(void) {
    TouchUi *t = mkwh(1600, 720);
    float cx, cy, R, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    TouchPrefs *p = touch_ui_prefs(t);

    down(t, 1, cx, cy, 0);
    TouchOut o = poll(t, MS);
    CHECK(o.lx == 0 && o.ly == 0);  // (the middle: nothing)
    move(t, 1, cx + R * 0.5f, cy, 2 * MS);
    o = poll(t, 3 * MS);
    CHECK(o.lx > 0 && o.ly == 0);
    CHECK(o.lx >= (int)(p->game_deadzone * 32767));  // (past the game's own dead zone at once)
    int walk = o.lx;
    move(t, 1, cx + R * 1.0f, cy, 4 * MS);
    int edge = poll(t, 5 * MS).lx;
    move(t, 1, cx + R * 1.45f, cy, 6 * MS);
    int run = poll(t, 7 * MS).lx;
    CHECK(walk < edge && edge < run);
    CHECK(run >= 32700);  // (past the edge: all the way)
    CHECK(edge < (int)(0.9f * 32767));  // (at the edge: still a walk)
    move(t, 1, cx, cy - R * 0.6f, 8 * MS);
    o = poll(t, 9 * MS);
    CHECK(o.ly > 0 && o.lx == 0);  // (up on screen is up for the game)
    move(t, 1, cx - R, cy + R, 10 * MS);
    o = poll(t, 11 * MS);
    CHECK(o.lx < 0 && o.ly < 0);
    up(t, 1, 0, 0, 12 * MS);
    o = poll(t, 13 * MS);
    CHECK(o.lx == 0 && o.ly == 0 && !touch_ui_locked(t));

    p->run_assist = false;  // (the stick is linear to its edge)
    down(t, 1, cx, cy, 20 * MS);
    move(t, 1, cx + R, cy, 21 * MS);
    CHECK(poll(t, 22 * MS).lx >= 32700);
    up(t, 1, 0, 0, 23 * MS);
    p->run_assist = true;

    // the run lock: slide up onto the padlock and lift
    down(t, 2, cx, cy, 30 * MS);
    move(t, 2, hx, hy + 2, 31 * MS);
    o = poll(t, 32 * MS);
    CHECK(o.ly == 32767 && o.lx == 0);  // (it shows the run it will lock)
    up(t, 2, hx, hy, 33 * MS);
    CHECK(touch_ui_locked(t));
    o = poll(t, 34 * MS);
    CHECK(o.ly == 32767 && o.lx == 0 && o.buttons == 0);
    // the camera works while locked, and a button that is not an attack leaves it
    down(t, 3, 800, 300, 40 * MS);
    move(t, 3, 860, 300, 41 * MS);
    CHECK(poll(t, 42 * MS).cam_dx > 0 && touch_ui_locked(t));
    up(t, 3, 860, 300, 43 * MS);
    const TouchCtl *bb = get(t, TID_B), *xx = get(t, TID_X);
    down(t, 4, bb->x, bb->y, 44 * MS);
    poll(t, 45 * MS);
    CHECK(touch_ui_locked(t));  // (a dodge on the run)
    up(t, 4, 0, 0, 46 * MS);
    down(t, 5, xx->x, xx->y, 47 * MS);  // an attack: draws the weapon, the run ends
    o = poll(t, 48 * MS);
    CHECK(!touch_ui_locked(t) && o.ly == 0);
    up(t, 5, 0, 0, 49 * MS);

    // locked again, then a touch on the pad ends it (and steers)
    down(t, 6, cx, cy, 50 * MS);
    move(t, 6, hx, hy, 51 * MS);
    up(t, 6, hx, hy, 52 * MS);
    CHECK(touch_ui_locked(t));
    down(t, 7, cx + R * 0.6f, cy, 53 * MS);
    CHECK(!touch_ui_locked(t));
    CHECK(poll(t, 54 * MS).lx > 0);
    up(t, 7, 0, 0, 55 * MS);
    // a tap straight on the padlock locks too, a second tap unlocks
    down(t, 8, hx, hy, 60 * MS);
    up(t, 8, hx, hy, 61 * MS);
    CHECK(touch_ui_locked(t));
    down(t, 9, hx, hy, 62 * MS);
    CHECK(!touch_ui_locked(t));
    move(t, 9, cx + R * 3, cy + R * 3, 63 * MS);  // (off the padlock: not arming)
    up(t, 9, cx + R * 3, cy + R * 3, 64 * MS);
    CHECK(!touch_ui_locked(t));
    p->run_lock = false;
    down(t, 10, hx, hy, 70 * MS);
    up(t, 10, hx, hy, 71 * MS);
    CHECK(!touch_ui_locked(t));  // (no lock when it is off)
    touch_ui_free(t);
}

static void test_camera(void) {
    TouchUi *t = mkwh(1600, 720);
    TouchPrefs *p = touch_ui_prefs(t);
    down(t, 1, 900, 300, 0);
    move(t, 1, 950, 280, MS);
    TouchOut o = poll(t, 2 * MS);
    CHECK(o.cam_dx > 0 && o.cam_dy < 0);
    NEAR(o.cam_dx / 50.0f, -o.cam_dy / 20.0f, 0.0001f);  // (the same turn per pixel both ways)
    float one = o.cam_dx;
    CHECK(poll(t, 3 * MS).cam_dx == 0);  // (given once)
    p->cam_sens = 2.0f;
    move(t, 1, 1000, 280, 4 * MS);
    NEAR(poll(t, 5 * MS).cam_dx, one * 2.0f, 0.01f);
    // the same swipe turns the same on a taller screen: it is in screen heights
    TouchUi *t2 = mkwh(2400, 1080);
    down(t2, 1, 1350, 450, 0);
    move(t2, 1, 1350 + 75, 450, MS);
    NEAR(poll(t2, 2 * MS).cam_dx, one, 0.01f);
    touch_ui_free(t2);
    W_ = 1600, H_ = 720;
    up(t, 1, 0, 0, 6 * MS);
    // right half only
    p->cam_right_only = true;
    p->cam_sens = 1.0f;
    down(t, 2, 400, 300, 10 * MS);
    move(t, 2, 450, 300, 11 * MS);
    CHECK(poll(t, 12 * MS).cam_dx == 0);
    up(t, 2, 0, 0, 13 * MS);
    down(t, 3, 1000, 300, 14 * MS);
    move(t, 3, 1050, 300, 15 * MS);
    CHECK(poll(t, 16 * MS).cam_dx > 0);
    up(t, 3, 0, 0, 17 * MS);
    touch_ui_free(t);
}

static void test_fingers_together(void) {
    TouchUi *t = mkwh(1600, 720);
    float cx, cy, R, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    const TouchCtl *x = get(t, TID_X);
    down(t, 1, cx + R * 0.8f, cy, 0);  // stick
    down(t, 2, x->x, x->y, MS);         // attack
    down(t, 3, 900, 300, 2 * MS);       // camera
    move(t, 3, 940, 300, 3 * MS);
    TouchOut o = poll(t, 4 * MS);
    CHECK(o.lx > 0 && o.buttons == SB(X) && o.cam_dx > 0);
    CHECK(touch_ui_fingers(t) == 3);
    up(t, 1, 0, 0, 5 * MS);
    o = poll(t, 6 * MS);
    CHECK(o.lx == 0 && o.buttons == SB(X));
    touch_ui_reset(t);  // (focus lost: everything lets go)
    o = poll(t, 7 * MS);
    CHECK(o.buttons == 0 && touch_ui_fingers(t) == 0);
    // a second finger on the stick is the camera's, not a second stick
    down(t, 4, cx, cy, 10 * MS);
    down(t, 5, cx + 10, cy + 10, 11 * MS);
    move(t, 5, cx + 60, cy + 10, 12 * MS);
    o = poll(t, 13 * MS);
    CHECK(o.cam_dx > 0);
    touch_ui_free(t);
}

static void test_hide_and_float(void) {
    TouchUi *t = mkwh(1600, 720);
    const TouchCtl *x = get(t, TID_X);
    down(t, 1, 900, 400, 0);
    poll(t, 500 * MS);
    CHECK(!touch_ui_hidden(t));
    TouchOut o = poll(t, 800 * MS);
    CHECK(touch_ui_hidden(t) && o.haptics == 1);
    up(t, 1, 900, 400, 900 * MS);
    down(t, 2, x->x, x->y, 1000 * MS);  // hidden: nothing presses
    CHECK(poll(t, 1001 * MS).buttons == 0);
    up(t, 2, 0, 0, 1100 * MS);
    down(t, 3, 900, 400, 2000 * MS);
    poll(t, 2800 * MS);
    CHECK(!touch_ui_hidden(t));  // (the same again brings them back)
    up(t, 3, 900, 400, 2900 * MS);
    // a swipe is no long press
    down(t, 4, 900, 400, 3000 * MS);
    move(t, 4, 960, 400, 3100 * MS);
    poll(t, 4000 * MS);
    CHECK(!touch_ui_hidden(t));
    up(t, 4, 0, 0, 4100 * MS);
    touch_ui_prefs(t)->long_hide = false;
    down(t, 5, 900, 400, 5000 * MS);
    poll(t, 6000 * MS);
    CHECK(!touch_ui_hidden(t));
    up(t, 5, 0, 0, 6100 * MS);

    // floating stick: it comes to the thumb
    TouchPrefs *p = touch_ui_prefs(t);
    p->floating_stick = true;
    down(t, 6, 500, 300, 7000 * MS);
    move(t, 6, 500 + 40, 300, 7001 * MS);
    o = poll(t, 7002 * MS);
    CHECK(o.lx > 0 && o.ly == 0);
    float cx, cy, R, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    NEAR(cx, 500, 0.5);
    NEAR(cy, 300, 0.5);
    up(t, 6, 0, 0, 7003 * MS);
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    CHECK(cx < 500);  // (back at its place)
    // the right half is still the camera's
    down(t, 7, 1200, 300, 7010 * MS);
    move(t, 7, 1240, 300, 7011 * MS);
    o = poll(t, 7012 * MS);
    CHECK(o.cam_dx > 0 && o.lx == 0);
    touch_ui_free(t);
}

static void test_left_handed(void) {
    TouchUi *t = mkwh(1600, 720);
    float cx, cy, R, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    CHECK(cx < 800);
    touch_ui_prefs(t)->left_handed = true;
    touch_ui_relayout(t);
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    CHECK(cx > 800);
    CHECK(get(t, TID_X)->x < 800);
    const TouchCtl *a = get(t, TID_A);
    down(t, 1, a->x, a->y, 0);
    CHECK(poll(t, MS).buttons == SB(A));
    touch_ui_free(t);
}

static void test_editor(void) {
    TouchUi *t = mkwh(1600, 720);
    const TouchCtl *x = get(t, TID_X);
    float x0 = x->x, y0 = x->y, w0 = x->w;
    touch_ui_nudge(t, TID_X, -40, 25);
    x = get(t, TID_X);
    NEAR(x->x, x0 - 40, 0.01);
    NEAR(x->y, y0 + 25, 0.01);
    touch_ui_nudge(t, TID_X, 99999, 99999);  // (dragged far off the screen: it stops at the edge, and does not pile up)
    x = get(t, TID_X);
    CHECK(x->x + x->w / 2 <= 1600.01f && x->y + x->h / 2 <= 720.01f);
    touch_ui_nudge(t, TID_X, -10, -10);
    x = get(t, TID_X);
    CHECK(x->x + x->w / 2 < 1600.0f - 5.0f);  // (one small drag back moves it back at once)
    touch_ui_set_scale(t, TID_X, 1.5f);
    NEAR(get(t, TID_X)->w, w0 * 1.5f, 0.01);
    touch_ui_set_scale(t, TID_X, 50.0f);
    NEAR(get(t, TID_X)->w, w0 * 2.0f, 0.01);
    // a moved button is where the thumb finds it
    touch_ui_reset_layout(t);
    touch_ui_nudge(t, TID_Y, 0, -60);
    const TouchCtl *y = get(t, TID_Y);
    down(t, 1, y->x, y->y, 0);
    CHECK(poll(t, MS).buttons == SB(Y));
    up(t, 1, 0, 0, 2 * MS);
    // the stick follows its size
    touch_ui_reset_layout(t);
    float cx, cy, R0, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R0, &kx, &ky, &hx, &hy, &hr, &arm);
    touch_ui_set_scale(t, TID_STICK, 1.4f);
    float R1;
    touch_ui_stick_geometry(t, &cx, &cy, &R1, &kx, &ky, &hx, &hy, &hr, &arm);
    NEAR(R1, R0 * 1.4f, 0.01);
    // saved and read back, and only what changed is written
    touch_ui_nudge(t, TID_A, 12, -7);
    CHECK(touch_ui_save(t, "test-touch2.ini"));
    TouchUi *u = mkwh(1600, 720);
    touch_ui_load(u, "test-touch2.ini");
    NEAR(get(u, TID_A)->x, get(t, TID_A)->x, 0.15);
    NEAR(get(u, TID_STICK)->w, get(t, TID_STICK)->w, 0.15);
    FILE *f = fopen("test-touch2.ini", "r");
    char buf[8192] = {0};
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    CHECK(strstr(buf, "layout_a =") && strstr(buf, "layout_stick =") && !strstr(buf, "layout_zl ="));
    remove("test-touch2.ini");
    touch_ui_free(t), touch_ui_free(u);
}

static void test_disabled_and_hidden_ids(void) {
    TouchUi *t = mkwh(1600, 720);
    touch_ui_prefs(t)->hidden |= 1u << TID_Y;
    touch_ui_relayout(t);
    CHECK(get(t, TID_Y) == NULL);
    const TouchCtl *x = get(t, TID_X);
    touch_ui_prefs(t)->enabled = false;
    CHECK(!touch_ui_active(t));
    CHECK(!touch_ui_finger(t, TEV_DOWN, 1, x->x / 1600, x->y / 720, 0));
    CHECK(poll(t, MS).buttons == 0);
    touch_ui_free(t);
}

static void test_active(void) {
    TouchUi *t = mkwh(1600, 720);
    const TouchCtl *x = get(t, TID_X);
    down(t, 1, x->x, x->y, 0);
    CHECK(poll(t, MS).buttons == SB(X));
    touch_ui_set_active(t, false);  // (a menu opens: everything lets go at once)
    CHECK(poll(t, 2 * MS).buttons == 0 && touch_ui_fingers(t) == 0);
    CHECK(!touch_ui_finger(t, TEV_DOWN, 2, x->x / 1600, x->y / 720, 3 * MS));
    touch_ui_set_active(t, true);
    CHECK(poll(t, 4 * MS).buttons == 0);
    // the camera can be taken between polls
    down(t, 3, 900, 300, 10 * MS);
    move(t, 3, 940, 300, 11 * MS);
    float dx, dy;
    touch_ui_take_camera(t, &dx, &dy);
    CHECK(dx > 0);
    CHECK(poll(t, 12 * MS).cam_dx == 0);
    touch_ui_free(t);
}

// ---- the settings menu: a few buttons, the rest of the screen is the menu's pointer's

static void check_menu_layout(int w, int h, float size, bool lefty) {
    TouchUi *t = mkwh(w, h);
    touch_ui_prefs(t)->left_handed = lefty;
    touch_ui_skin(t)->size = size;
    touch_ui_set_menu(t, true);
    CHECK(touch_ui_menu(t));
    CHECK(touch_ui_count(t) == 12);
    for (int i = 0; i < touch_ui_count(t); i++) {
        const TouchCtl *c = touch_ui_control(t, i);
        bool inside = c->x - c->w / 2 >= -0.5f && c->x + c->w / 2 <= w + 0.5f && c->y - c->h / 2 >= -0.5f && c->y + c->h / 2 <= h + 0.5f;
        if (!inside) printf("  menu: off screen: ctl %d at %dx%d size %.1f\n", c->id, w, h, size);
        CHECK(inside);
        for (int j = i + 1; j < touch_ui_count(t); j++) {
            const TouchCtl *d = touch_ui_control(t, j);
            if (overlap(c, d)) printf("  menu: overlap: ctl %d and %d at %dx%d size %.1f\n", c->id, d->id, w, h, size);
            CHECK(!overlap(c, d));
        }
    }
    touch_ui_free(t);
}

static void test_menu(void) {
    int shapes[][2] = {{1280, 720}, {1600, 720}, {960, 720}, {2400, 1080}, {1680, 720}, {2400, 1080}};
    for (unsigned s = 0; s < sizeof shapes / sizeof *shapes; s++)
        for (int lefty = 0; lefty < 2; lefty++) {
            check_menu_layout(shapes[s][0], shapes[s][1], 0.7f, lefty);
            check_menu_layout(shapes[s][0], shapes[s][1], 1.0f, lefty);
            check_menu_layout(shapes[s][0], shapes[s][1], 1.2f, lefty);
        }

    TouchUi *t = mkwh(1600, 720);
    TouchPrefs *p = touch_ui_prefs(t);
    p->hold = 1u << TID_A;       // (a hold-toggle of the hunt: not in the menu)
    p->hidden = 1u << TID_B;     // (hidden in the hunt: shown in the menu)
    const TouchCtl *a0 = get(t, TID_A);
    float ax = a0->x, ay = a0->y;
    touch_ui_set_menu(t, true);
    CHECK(get(t, TID_B) != NULL);
    CHECK(get(t, TID_STICK) == NULL && get(t, TID_GEAR) == NULL && get(t, TID_ZL) == NULL);
    const TouchCtl *a = get(t, TID_A), *dp = get(t, TID_DUP), *dn = get(t, TID_DDOWN);
    CHECK(dp->y < dn->y);
    float cx = a->x, cy = a->y;
    CHECK(touch_ui_finger(t, TEV_DOWN, 1, cx / W_, cy / H_, 1000));
    TouchOut o = poll(t, 2000);
    CHECK(o.buttons == (1ull << 0));
    CHECK(touch_ui_finger(t, TEV_UP, 1, cx / W_, cy / H_, 3000));
    o = poll(t, 4000);
    CHECK(o.buttons == 0);   // (no hold-toggle: the finger's up lets it go)
    // empty ground: the menu's pointer's
    CHECK(!touch_ui_finger(t, TEV_DOWN, 2, 0.5f, 0.4f, 5000));
    CHECK(!touch_ui_finger(t, TEV_MOVE, 2, 0.55f, 0.4f, 5500));
    CHECK(!touch_ui_finger(t, TEV_UP, 2, 0.55f, 0.4f, 6000));
    o = poll(t, 7000);
    CHECK(o.buttons == 0 && o.lx == 0 && o.ly == 0 && o.cam_dx == 0 && o.cam_dy == 0 && o.item_steps == 0);
    // held long on empty ground: no hiding in the menu
    CHECK(!touch_ui_finger(t, TEV_DOWN, 3, 0.5f, 0.4f, 8000));
    o = poll(t, 8000 + 2000000000ull);
    CHECK(!touch_ui_hidden(t));
    CHECK(!touch_ui_finger(t, TEV_UP, 3, 0.5f, 0.4f, 8000 + 2000000000ull));
    // Plus and Minus, and the d-pad's right, together
    const TouchCtl *pl = get(t, TID_PLUS), *dr = get(t, TID_DRIGHT);
    float plx = pl->x, ply = pl->y, drx = dr->x, dry = dr->y;
    touch_ui_finger(t, TEV_DOWN, 4, plx / W_, ply / H_, 9e9);
    touch_ui_finger(t, TEV_DOWN, 5, drx / W_, dry / H_, 9e9);
    o = poll(t, 9e9 + 1000);
    CHECK(o.buttons == ((1ull << 10) | (1ull << 14)));
    touch_ui_finger(t, TEV_UP, 4, plx / W_, ply / H_, 9e9 + 2000);
    touch_ui_finger(t, TEV_UP, 5, drx / W_, dry / H_, 9e9 + 2000);
    // back to the hunt: its layout and its prefs as they were
    touch_ui_set_menu(t, false);
    CHECK(!touch_ui_menu(t));
    a = get(t, TID_A);
    CHECK(a && fabsf(a->x - ax) < 0.01f && fabsf(a->y - ay) < 0.01f);
    CHECK(get(t, TID_B) == NULL && get(t, TID_STICK) != NULL);
    CHECK(p->hold == (1u << TID_A) && p->hidden == (1u << TID_B));
    for (int i = 0; i < TID_COUNT; i++) CHECK(p->ox[i] == 0.0f && p->sc[i] == 1.0f);
    touch_ui_free(t);
}

static void test_ini(void) {
    TouchUi *t = mkwh(1600, 720);
    TouchPrefs *p = touch_ui_prefs(t);
    p->left_handed = true, p->layout = TLAYOUT_ARC, p->cam_sens = 1.7f, p->floating_stick = true, p->hold = 1u << TID_L | 1u << TID_ZL;
    p->hidden = 1u << TID_GEAR;
    touch_skin_preset(touch_ui_skin(t), 2);
    touch_ui_skin(t)->c[TS_ACCENT] = 0x12345678;
    touch_ui_skin(t)->opacity = 0.5f;
    const char *path = "test-touch.ini";
    CHECK(touch_ui_save(t, path));
    TouchUi *u = mkwh(1600, 720);
    touch_ui_load(u, path);
    TouchPrefs *q = touch_ui_prefs(u);
    CHECK(q->left_handed && q->layout == TLAYOUT_ARC && q->floating_stick && q->enabled_auto && q->enabled);
    NEAR(q->cam_sens, 1.7f, 0.001);
    CHECK(q->hold == (1u << TID_L | 1u << TID_ZL) && q->hidden == 1u << TID_GEAR);
    CHECK(touch_ui_skin(u)->c[TS_ACCENT] == 0x12345678);
    NEAR(touch_ui_skin(u)->opacity, 0.5f, 0.001);
    CHECK(!strcmp(touch_ui_skin(u)->name, "Glass") && touch_ui_skin(u)->shape == TSH_ROUNDED);
    // bad values are held in range, unknown keys and a missing file are harmless
    FILE *f = fopen(path, "w");
    fputs("[touch]\ncamera_sensitivity = 99\nwalk_cap = 0\nbogus = 1\n[skin]\nopacity = -4\naccent = nonsense\nsize = 9\n", f);
    fclose(f);
    TouchUi *v = mkwh(1600, 720);
    touch_ui_load(v, path);
    NEAR(touch_ui_prefs(v)->cam_sens, 3.0f, 0.001);
    NEAR(touch_ui_prefs(v)->walk_cap, 0.4f, 0.001);
    NEAR(touch_ui_skin(v)->opacity, 0.15f, 0.001);
    CHECK(touch_ui_skin(v)->size <= 1.5f);
    CHECK(touch_ui_skin(v)->c[TS_ACCENT] == 0xf2a33ae6);  // (kept)
    touch_ui_load(v, "no-such-file.ini");
    remove(path);
    TColor c = 0;
    CHECK(touch_color_parse("#ff8800", &c) && c == 0xff8800ff);
    CHECK(touch_color_parse("FF880080", &c) && c == 0xff880080);
    CHECK(!touch_color_parse("#ff88", &c) && !touch_color_parse("#gg0000", &c) && !touch_color_parse("", &c));
    touch_ui_free(t), touch_ui_free(u), touch_ui_free(v);
}

// ---- pictures

static FILE *svg;
static void hex(TColor c, char *rgb, float *a) {
    snprintf(rgb, 8, "#%06X", (unsigned)(c >> 8));
    *a = (float)(c & 0xff) / 255.0f;
}
static void paint_style(char *out, size_t n, TColor fill, TColor stroke, float sw) {
    char fr[8], sr[8];
    float fa, sa;
    hex(fill, fr, &fa), hex(stroke, sr, &sa);
    snprintf(out, n, "fill=\"%s\" fill-opacity=\"%.3f\" stroke=\"%s\" stroke-opacity=\"%.3f\" stroke-width=\"%.2f\" stroke-linecap=\"round\" stroke-linejoin=\"round\"",
             fa > 0 ? fr : "none", fa, sa > 0 ? sr : "none", sa, sw);
}
static void s_circle(void *u, float x, float y, float r, TColor fill, TColor stroke, float sw) {
    char st[300];
    (void)u;
    paint_style(st, sizeof st, fill, stroke, sw);
    fprintf(svg, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\" %s/>\n", x, y, r, st);
}
static void s_rrect(void *u, float x, float y, float w, float h, float rad, TColor fill, TColor stroke, float sw) {
    char st[300];
    (void)u;
    paint_style(st, sizeof st, fill, stroke, sw);
    fprintf(svg, "<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"%.1f\" rx=\"%.1f\" %s/>\n", x - w / 2, y - h / 2, w, h, rad, st);
}
static void s_poly(void *u, const float *xy, int n, TColor fill, TColor stroke, float sw, bool closed) {
    char st[300];
    (void)u;
    paint_style(st, sizeof st, fill, stroke, sw);
    fprintf(svg, "<%s points=\"", closed ? "polygon" : "polyline");
    for (int i = 0; i < n; i++) fprintf(svg, "%.1f,%.1f ", xy[2 * i], xy[2 * i + 1]);
    fprintf(svg, "\" %s/>\n", st);
}
static void s_text(void *u, float x, float y, float size, const char *s, TColor col) {
    char rgb[8];
    float a;
    (void)u;
    hex(col, rgb, &a);
    fprintf(svg, "<text x=\"%.1f\" y=\"%.1f\" font-family=\"DejaVu Sans, sans-serif\" font-weight=\"bold\" font-size=\"%.1f\" text-anchor=\"middle\" dominant-baseline=\"central\" fill=\"%s\" fill-opacity=\"%.3f\">%s</text>\n", x, y, size, rgb, a, s);
}

static void scene(int w, int h) {  // a stand-in for the game: sky, hills, a monster-ish shape
    fprintf(svg, "<rect width=\"%d\" height=\"%d\" fill=\"#3b5a78\"/>\n<rect y=\"%d\" width=\"%d\" height=\"%d\" fill=\"#46634a\"/>\n", w, h, h * 55 / 100, w, h);
    fprintf(svg, "<path d=\"M0 %d Q%d %d %d %d T%d %d V%d H0Z\" fill=\"#587a52\"/>\n", h * 58 / 100, w / 4, h * 40 / 100, w / 2, h * 56 / 100, w, h * 52 / 100, h);
    fprintf(svg, "<ellipse cx=\"%d\" cy=\"%d\" rx=\"%d\" ry=\"%d\" fill=\"#1b2028\"/>\n", w / 2, h * 62 / 100, w / 11, h / 9);
    fprintf(svg, "<ellipse cx=\"%d\" cy=\"%d\" rx=\"%d\" ry=\"%d\" fill=\"#1b2028\"/>\n", w / 2 + w / 12, h * 54 / 100, w / 40, h / 22);
    fprintf(svg, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" rx=\"4\" fill=\"#000\" fill-opacity=\".45\"/>\n", w / 55, h / 14, w / 7, h / 60);
    fprintf(svg, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" rx=\"4\" fill=\"#7BC96F\"/>\n", w / 55, h / 14, w / 9, h / 60);
}

static void dump(const char *dir, const char *name, int w, int h, int preset, int layout, bool lefty, bool pressed) {
    TouchUi *t = mkwh(w, h);
    touch_skin_preset(touch_ui_skin(t), preset);
    TouchPrefs *p = touch_ui_prefs(t);
    p->layout = layout, p->left_handed = lefty;
    touch_ui_relayout(t);
    float cx, cy, R, kx, ky, hx, hy, hr;
    bool arm;
    touch_ui_stick_geometry(t, &cx, &cy, &R, &kx, &ky, &hx, &hy, &hr, &arm);
    if (pressed) {  // a hunt in progress: the thumb up-right on the stick, an attack, a shoulder
        down(t, 1, cx + R * 0.4f, cy - R * 0.9f, 0);
        down(t, 2, get(t, TID_X)->x, get(t, TID_X)->y, 0);
        down(t, 3, get(t, TID_R)->x, get(t, TID_R)->y, 0);
        poll(t, MS);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/%s.svg", dir, name);
    svg = fopen(path, "w");
    if (!svg) return;
    fprintf(svg, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" viewBox=\"0 0 %d %d\">\n", w, h, w, h);
    scene(w, h);
    TouchPainter pt = {NULL, s_circle, s_rrect, s_poly, s_text};
    touch_ui_paint(t, &pt);
    fprintf(svg, "</svg>\n");
    fclose(svg);
    touch_ui_free(t);
}

int main(int argc, char **argv) {
    test_layout();
    test_buttons();
    test_stick_and_lock();
    test_camera();
    test_fingers_together();
    test_hide_and_float();
    test_left_handed();
    test_editor();
    test_disabled_and_hidden_ids();
    test_active();
    test_menu();
    test_ini();
    if (argc > 2 && !strcmp(argv[1], "--svg")) {
        for (int i = 0; i < TOUCH_PRESETS; i++) {
            char n[64];
            snprintf(n, sizeof n, "skin%d-%s-rest", i, touch_preset_name(i));
            dump(argv[2], n, 1280, 720, i, TLAYOUT_DIAMOND, false, false);
            snprintf(n, sizeof n, "skin%d-%s-hunt", i, touch_preset_name(i));
            dump(argv[2], n, 1280, 720, i, TLAYOUT_ARC, false, true);
        }
        dump(argv[2], "wide-20x9-diamond", 1600, 720, 0, TLAYOUT_DIAMOND, false, true);
        dump(argv[2], "left-handed-arc", 1280, 720, 0, TLAYOUT_ARC, true, true);
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
