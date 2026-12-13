// Touch controls: the look. A skin is a handful of colours and sizes; every control is painted from it
// (runtime/touch/touch.c). Skins are plain text (touch.ini, [skin]), so they can be shared and edited by hand.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t TColor;  // 0xRRGGBBAA

enum {
    TS_FILL, TS_FILL_DOWN,      // a button's body, at rest / pressed
    TS_STROKE, TS_STROKE_DOWN,  // its outline
    TS_GLYPH, TS_GLYPH_DOWN,    // its letter or icon
    TS_ACCENT, TS_ACCENT_DOWN,  // the main attack buttons' body, at rest / pressed
    TS_ACCENT_GLYPH,            // their letter
    TS_STICK_BASE, TS_STICK_KNOB, TS_STICK_RING,  // the movement stick: plate, thumb, run ring
    TS_LOCK, TS_LOCK_ON,       // the run lock's handle, off / locked
    TS_SHADOW,                  // the soft shadow under everything
    TS_COLORS
};

enum { TSH_CIRCLE, TSH_ROUNDED, TSH_DIAMOND, TSH_SHAPES };  // the face buttons' outline

typedef struct {
    char name[32];
    TColor c[TS_COLORS];
    float opacity;        // 0.15 .. 1: everything's alpha, on top of each colour's own
    float stroke;         // outline width in units (1 unit = 1% of the screen's height): 0 .. 1.2
    float size;           // 0.6 .. 1.5: every control's size
    float pressed_scale;  // 0.8 .. 1: a pressed button shrinks to this
    float glyph_scale;    // 0.6 .. 1.4: letters and icons
    int shape;            // TSH_*
    bool rings;           // a second, thinner ring inside each button
} TouchSkin;

#define TOUCH_PRESETS 5
extern const char *const touch_color_names[TS_COLORS];  // the keys in the file, and the editor's rows
const char *touch_preset_name(int i);
void touch_skin_preset(TouchSkin *s, int i);  // i in 0 .. TOUCH_PRESETS - 1 (others: the first)

// "#RRGGBB" or "#RRGGBBAA" (also without the #). false: not a colour; *out is left alone.
bool touch_color_parse(const char *text, TColor *out);
void touch_color_format(TColor c, char out[10]);  // "#RRGGBBAA"

// One "key = value" of the skin (a line of the file's [skin] section). false: not a skin key.
bool touch_skin_set(TouchSkin *s, const char *key, const char *value);
void touch_skin_write(const TouchSkin *s, FILE *f);  // the [skin] section's lines

#ifdef __cplusplus
}
#endif
