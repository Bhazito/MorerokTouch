// Touch controls in the overlay: painting them, and the "Touch controls" window (skin, colours, behaviour, layout editor).
// C and C++.
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Game thread, once an overlay frame, after ImGui::NewFrame: paints the controls and the window. display: the overlay's size
// in pixels; language: the settings menu's (0 English, 1 Spanish).
void touch_imgui_frame(float display_w, float display_h, int language);
// The overlay frame has something of the controls' to draw (so it is not skipped as empty).
bool touch_imgui_wants_frame(void);
// The settings menu's row: opens the window.
void touch_imgui_open(void);
bool touch_imgui_is_open(void);

#ifdef __cplusplus
}
#endif
