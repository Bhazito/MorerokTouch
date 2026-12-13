// Touch controls: the port's side (SDL events, the game's input, vibration). The fork's hooks in runtime/host_input.c are
// the only callers; see docs/FORK.md.
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

// host_input_event, first line: true = the event was the touch controls' (a finger on them, or the touch-as-mouse that
// the same finger made while they are in play): the port ignores it.
bool touch_hook_event(const SDL_Event *e);
// host_input_update, once, before act_update: adds the controls' presses, left stick and camera to what the frame has.
// blocked: a menu (the game's, the overlay's) or a text entry has the input, so the controls let go and hide.
void touch_hook_update(bool blocked, uint64_t *buttons, int *lx, int *ly, int *rx, int *ry);
