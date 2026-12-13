// Touch controls: what the ImGui side (touch_imgui.cpp) and the host side (touch_hook.c) share. No SDL in here.
#pragma once
#include <stdbool.h>

#include "touch.h"

#ifdef __cplusplus
extern "C" {
#endif

// The engine is touched by the host thread (fingers, the frame's poll) and the game thread (painting, the menu): this lock
// guards it. touch_glue_ui is NULL until the host has started it.
void touch_glue_lock(void);
void touch_glue_unlock(void);
TouchUi *touch_glue_ui(void);
bool touch_glue_save_nolock(void);  // touch.ini beside mhgurecomp.ini; the caller holds the lock
bool touch_glue_visible(void);  // the controls are painted this frame (takes the lock itself)

#ifdef __cplusplus
}
#endif
