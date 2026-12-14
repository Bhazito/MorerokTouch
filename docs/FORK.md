# This fork: touch controls

A fork of [morerokk/MHGURecomp](https://github.com/morerokk/MHGURecomp) (MIT) that adds on-screen touch controls for
Android and for touch-screen PCs. Everything it adds lives in its own files; upstream's files carry a handful of marked lines.

The touch code is written from scratch for this fork. It does not use code from any other touch-control project.

## What it adds

* A movement stick with a run assist (inside the stick walks, past its edge runs) and a run lock (slide up onto the padlock and lift).
* A / B / X / Y, L / R / ZL / ZR, Plus, Minus, the item bar's arrows, optional d-pad and stick clicks, and a gear that opens the settings menu.
* The camera under any free finger; sliding from one button to another presses both; a finger held still on empty ground hides the controls.
* In the settings menu the controls become the few buttons that menu takes: d-pad (move), A / B (confirm / back), X / Y, L / R (pages) and Plus / Minus (change values). A finger anywhere else is the menu's pointer, as before.
* Automatic mode: the controls hide when a controller or a key is used and come back on a touch.
* **Settings → Touch controls...**: skin presets (Ember, Ivory, Glass, Night, Pad), every colour, opacity, outline, size, shapes; layout (diamond / arc), left-handed, floating stick, hold-toggle buttons, haptics, camera speed; a layout editor (drag any control, resize it).
* `touch.ini` beside `mhgurecomp.ini` holds all of it as plain text (`[touch]` and `[skin]`), so a skin can be shared by copying the file.

## Where it is

| Path | What |
| --- | --- |
| `runtime/touch/touch.c`, `touch.h` | the behaviour: no SDL, no ImGui |
| `runtime/touch/touch_skin.c`, `touch_skin.h` | colours, presets, `[skin]` |
| `runtime/touch/touch_hook.c` | SDL events, the game's input, vibration |
| `runtime/touch/touch_imgui.cpp` | painting and the settings window |
| `tests/test_touch.c` | `make test-touch` (needs no game files) |
| `touch.mk` | the build rules |

## The hooks in upstream's files

Each one is marked `this fork` in a comment. If upstream moves the code around, these are the places to put back.

1. `Makefile`: one line, `include touch.mk`, after `RT_OBJ`.
2. `runtime/host_input.c`:
   * `#include "touch/touch_hook.h"`;
   * first line of `host_input_event`: `if (touch_hook_event(e)) return;`;
   * a block in `host_input_update`, right before `static bool menu, menu_face_release;`, calling `touch_hook_update(...)` (it comes before the settings menu reads the buttons, so the touch buttons drive that menu too).
3. `runtime/overlay.cpp`: the include, `touch_imgui_wants_frame()` added to the "nothing to draw" test, and `touch_imgui_frame(...)` right after `ImGui::NewFrame()`.
4. `runtime/settings_panel.cpp`: the include and one `action(r, "touch", ...)` row after "Keybinds".

`tools/check-hooks.sh` lists them and tells you which one is missing.

## Following upstream

```sh
tools/sync-upstream.sh            # fetch upstream, merge its newest release tag
tools/sync-upstream.sh v0.21.7    # or a given tag / branch
```

It adds the `upstream` remote if needed, merges, and runs `tools/check-hooks.sh`. A merge conflict will only ever be in the
four files above; keep both sides. Then run `make test-touch`.

## Not done yet

Bow / bowgun layouts, hunter arts shortcut, swiping the item bar, PNG skins, rearranging the game's own HUD, a touch UI for the Smithy.
Android feel needs tuning on a device: camera speed (`camera_sensitivity` in `touch.ini`) and the walk range are the first things to adjust.
