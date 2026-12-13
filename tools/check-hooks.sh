#!/bin/sh
# Lists this fork's hooks in upstream's files and reports a missing one. Exit 1 if any is missing.
cd "$(dirname "$0")/.." || exit 2
bad=0
need() { # file, text
    if grep -q "$2" "$1"; then echo "ok       $1: $2"; else echo "MISSING  $1: $2"; bad=1; fi
}
need Makefile 'include touch.mk'
need runtime/host_input.c 'touch_hook_event(e)'
need runtime/host_input.c 'touch_hook_update('
need runtime/host_input.c 'touch/touch_hook.h'
need runtime/overlay.cpp 'touch_imgui_wants_frame()'
need runtime/overlay.cpp 'touch_imgui_frame('
need runtime/overlay.cpp 'touch/touch_imgui.h'
need runtime/settings_panel.cpp 'touch_imgui_open()'
need runtime/settings_panel.cpp 'touch/touch_imgui.h'
[ $bad = 0 ] && echo "all hooks present" || echo "some hooks are missing: see docs/FORK.md"
exit $bad
