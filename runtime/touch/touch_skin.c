#include "touch_skin.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

const char *const touch_color_names[TS_COLORS] = {
    "fill", "fill_down", "stroke", "stroke_down", "glyph", "glyph_down", "accent", "accent_down", "accent_glyph",
    "stick_base", "stick_knob", "stick_ring", "lock", "lock_on", "shadow",
};

#define RGBA(r, g, b, a) (((TColor)(r) << 24) | ((TColor)(g) << 16) | ((TColor)(b) << 8) | (TColor)(a))

// The presets. 0 is the default: a dark glass plate with a warm accent, thin outlines, readable over grass and snow alike.
static const TouchSkin presets[TOUCH_PRESETS] = {
    {"Ember",
     {RGBA(0x16, 0x16, 0x1b, 0xb4), RGBA(0x3a, 0x2c, 0x1a, 0xd8), RGBA(0xf2, 0xa3, 0x3a, 0xb0), RGBA(0xff, 0xc8, 0x6a, 0xff),
      RGBA(0xf2, 0xa3, 0x3a, 0xff), RGBA(0xff, 0xe0, 0xa8, 0xff), RGBA(0xf2, 0xa3, 0x3a, 0xe6), RGBA(0xff, 0xc0, 0x60, 0xff),
      RGBA(0x17, 0x14, 0x10, 0xff), RGBA(0x12, 0x12, 0x16, 0x8c), RGBA(0xf2, 0xa3, 0x3a, 0xd0), RGBA(0xf2, 0xa3, 0x3a, 0x66),
      RGBA(0x16, 0x16, 0x1b, 0xb4), RGBA(0xf2, 0xa3, 0x3a, 0xff), RGBA(0x00, 0x00, 0x00, 0x55)},
     0.92f, 0.45f, 1.0f, 0.92f, 1.0f, TSH_CIRCLE, true},
    {"Ivory",
     {RGBA(0xef, 0xe6, 0xd2, 0xc8), RGBA(0xc9, 0xa2, 0x4a, 0xe0), RGBA(0xc9, 0xa2, 0x4a, 0xd0), RGBA(0x8a, 0x6a, 0x22, 0xff),
      RGBA(0x5a, 0x41, 0x28, 0xff), RGBA(0x3a, 0x28, 0x14, 0xff), RGBA(0xc9, 0xa2, 0x4a, 0xf0), RGBA(0xe3, 0xbf, 0x66, 0xff),
      RGBA(0xef, 0xe6, 0xd2, 0xff), RGBA(0xef, 0xe6, 0xd2, 0x66), RGBA(0xc9, 0xa2, 0x4a, 0xe6), RGBA(0xc9, 0xa2, 0x4a, 0x80),
      RGBA(0xef, 0xe6, 0xd2, 0xc8), RGBA(0xc9, 0xa2, 0x4a, 0xff), RGBA(0x00, 0x00, 0x00, 0x40)},
     0.92f, 0.4f, 1.0f, 0.92f, 1.0f, TSH_CIRCLE, true},
    {"Glass",
     {RGBA(0xff, 0xff, 0xff, 0x24), RGBA(0xff, 0xff, 0xff, 0x52), RGBA(0xff, 0xff, 0xff, 0xb4), RGBA(0xff, 0xff, 0xff, 0xff),
      RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0x5e, 0xc8, 0xd8, 0x55), RGBA(0x5e, 0xc8, 0xd8, 0xa0),
      RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0xff, 0xff, 0xff, 0x16), RGBA(0xff, 0xff, 0xff, 0x48), RGBA(0xff, 0xff, 0xff, 0x40),
      RGBA(0xff, 0xff, 0xff, 0x24), RGBA(0x5e, 0xc8, 0xd8, 0xff), RGBA(0x00, 0x00, 0x00, 0x30)},
     0.95f, 0.35f, 1.0f, 0.94f, 1.0f, TSH_ROUNDED, false},
    {"Night",
     {RGBA(0x0e, 0x12, 0x1c, 0xc0), RGBA(0x1d, 0x2c, 0x4a, 0xe0), RGBA(0x4f, 0x8c, 0xff, 0x90), RGBA(0x8f, 0xb8, 0xff, 0xff),
      RGBA(0xcf, 0xdc, 0xff, 0xff), RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0x2f, 0x6b, 0xe8, 0xe6), RGBA(0x5c, 0x90, 0xff, 0xff),
      RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0x0e, 0x12, 0x1c, 0x8c), RGBA(0x4f, 0x8c, 0xff, 0xd0), RGBA(0x4f, 0x8c, 0xff, 0x66),
      RGBA(0x0e, 0x12, 0x1c, 0xc0), RGBA(0x4f, 0x8c, 0xff, 0xff), RGBA(0x00, 0x00, 0x00, 0x60)},
     0.92f, 0.5f, 1.0f, 0.92f, 1.0f, TSH_DIAMOND, true},
    {"Pad",  // a controller's own look: grey bodies, the face letters in plain white
     {RGBA(0x44, 0x46, 0x4c, 0xc8), RGBA(0x70, 0x73, 0x7c, 0xe8), RGBA(0x1c, 0x1d, 0x20, 0xe0), RGBA(0xe0, 0xe0, 0xe0, 0xff),
      RGBA(0xe8, 0xe8, 0xe8, 0xff), RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0x5a, 0x5d, 0x66, 0xd8), RGBA(0x86, 0x8a, 0x95, 0xff),
      RGBA(0xff, 0xff, 0xff, 0xff), RGBA(0x30, 0x32, 0x37, 0x99), RGBA(0x8a, 0x8d, 0x96, 0xe0), RGBA(0x1c, 0x1d, 0x20, 0x80),
      RGBA(0x44, 0x46, 0x4c, 0xc8), RGBA(0xf0, 0xc0, 0x40, 0xff), RGBA(0x00, 0x00, 0x00, 0x50)},
     0.9f, 0.6f, 1.0f, 0.93f, 1.0f, TSH_CIRCLE, false},
};

const char *touch_preset_name(int i) { return presets[i >= 0 && i < TOUCH_PRESETS ? i : 0].name; }

void touch_skin_preset(TouchSkin *s, int i) { *s = presets[i >= 0 && i < TOUCH_PRESETS ? i : 0]; }

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool touch_color_parse(const char *t, TColor *out) {
    while (*t == ' ' || *t == '\t') t++;
    if (*t == '#') t++;
    int n = 0;
    uint32_t v = 0;
    for (; hexval((unsigned char)t[n]) >= 0 && n < 9; n++) v = v << 4 | (uint32_t)hexval((unsigned char)t[n]);
    for (const char *e = t + n; *e; e++)
        if (*e != ' ' && *e != '\t' && *e != '\r' && *e != '\n') return false;
    if (n == 6) *out = v << 8 | 0xff;
    else if (n == 8) *out = v;
    else return false;
    return true;
}

void touch_color_format(TColor c, char out[10]) { snprintf(out, 10, "#%08X", (unsigned)c); }

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static const char *const shape_names[TSH_SHAPES] = {"circle", "rounded", "diamond"};

bool touch_skin_set(TouchSkin *s, const char *key, const char *val) {
    for (int i = 0; i < TS_COLORS; i++)
        if (!strcmp(key, touch_color_names[i])) {
            TColor c;
            if (touch_color_parse(val, &c)) s->c[i] = c;
            return true;
        }
    if (!strcmp(key, "name")) {
        snprintf(s->name, sizeof s->name, "%s", val);
        size_t n = strlen(s->name);
        while (n && (s->name[n - 1] == '\r' || s->name[n - 1] == '\n' || s->name[n - 1] == ' ')) s->name[--n] = 0;
    } else if (!strcmp(key, "opacity")) s->opacity = clampf((float)atof(val), 0.15f, 1.0f);
    else if (!strcmp(key, "stroke")) s->stroke = clampf((float)atof(val), 0.0f, 1.2f);
    else if (!strcmp(key, "size")) s->size = clampf((float)atof(val), 0.6f, 1.5f);
    else if (!strcmp(key, "pressed_scale")) s->pressed_scale = clampf((float)atof(val), 0.8f, 1.0f);
    else if (!strcmp(key, "glyph_scale")) s->glyph_scale = clampf((float)atof(val), 0.6f, 1.4f);
    else if (!strcmp(key, "rings")) s->rings = atoi(val) != 0 || !strncmp(val, "on", 2) || !strncmp(val, "true", 4);
    else if (!strcmp(key, "shape")) {
        for (int i = 0; i < TSH_SHAPES; i++)
            if (!strncmp(val, shape_names[i], strlen(shape_names[i]))) s->shape = i;
    } else return false;
    return true;
}

void touch_skin_write(const TouchSkin *s, FILE *f) {
    fprintf(f, "name = %s\n", s->name);
    for (int i = 0; i < TS_COLORS; i++) {
        char hex[10];
        touch_color_format(s->c[i], hex);
        fprintf(f, "%s = %s\n", touch_color_names[i], hex);
    }
    fprintf(f, "opacity = %.2f\nstroke = %.2f\nsize = %.2f\npressed_scale = %.2f\nglyph_scale = %.2f\n", s->opacity,
            s->stroke, s->size, s->pressed_scale, s->glyph_scale);
    fprintf(f, "shape = %s\nrings = %d\n", shape_names[s->shape >= 0 && s->shape < TSH_SHAPES ? s->shape : 0], s->rings ? 1 : 0);
}
