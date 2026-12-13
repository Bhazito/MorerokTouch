# Touch controls (this fork's addition): everything the fork builds beyond upstream's Makefile. Upstream's Makefile has one
# line for it: `include touch.mk`, after RT_OBJ is defined. See docs/FORK.md.
RT_SRC += $(wildcard runtime/touch/*.c)
RT_OBJ += $(O)/rt/touch/touch_imgui.o
RT_HDRS += $(wildcard runtime/touch/*.h)

$(O)/rt/touch/touch_imgui.o: runtime/touch/touch_imgui.cpp runtime/touch/touch_imgui.h runtime/touch/touch.h runtime/touch/touch_skin.h runtime/touch/touch_glue.h
	@mkdir -p $(dir $@)
	$(CXX) $(IMGUIFLAGS) $(IMGUI_VK_INC) -Wall -Iruntime -Iruntime/touch -c $< -o $@

# The engine alone (no SDL, no game files): make test-touch
.PHONY: test-touch
test-touch:
	@mkdir -p $(O)/touch-test
	$(CC) -std=c11 -O2 -Wall -Wextra -Iruntime/touch tests/test_touch.c runtime/touch/touch.c runtime/touch/touch_skin.c -lm -o $(O)/touch-test/test-touch
	$(O)/touch-test/test-touch
