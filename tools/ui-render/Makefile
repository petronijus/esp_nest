# Host UI renderer: the firmware's UI (nest_ui.c + its fonts and glow
# images) on LVGL 9.6 for the build machine, rendered to the README images.
#
#   make -C tools/ui-render          # -> docs/images/ui/*.png
#   make -C tools/ui-render clean
#
# Needs a C compiler, git (fetches LVGL once into build/) and ImageMagick 7
# (`magick`). Every screen is cut to the round 480x480 panel with a
# transparent outside. Re-run after any visible UI change and commit the
# PNGs with it.

CC      ?= cc
LVGL_VERSION := $(shell sed -n 's/^LVGL_VERSION = "\(.*\)"$$/\1/p' ../../esphome/esp-nest-components/esp_nest/__init__.py)
VERSION := $(shell cat ../../version.txt)
COMP    := ../../esphome/esp-nest-components/esp_nest
BUILD   := build
LVGL    := $(BUILD)/lvgl-$(LVGL_VERSION)
OUT     := ../../docs/images/ui

SCREENS := menu-lights detail-lights menu-fan detail-fan \
           menu-blinds detail-blinds menu-sound detail-sound

CFLAGS  ?= -O2 -g
CPPFLAGS := -DLV_CONF_INCLUDE_SIMPLE -I. -Istub -I$(LVGL) -I$(COMP) \
            -DNEST_VERSION='"$(VERSION)"' -DESPHOME_LOG_LEVEL=2

UI_SRCS := $(COMP)/nest_ui.c $(COMP)/status_line.c \
           $(wildcard $(COMP)/font_*.c) $(wildcard $(COMP)/bg-glow-*.c)

.PHONY: all clean
all: $(addprefix $(OUT)/,$(addsuffix .png,$(SCREENS))) $(OUT)/menu.png

$(LVGL)/lvgl.h:
	mkdir -p $(BUILD)
	git clone --quiet --depth 1 --branch v$(LVGL_VERSION) https://github.com/lvgl/lvgl.git $(LVGL)

# LVGL as one static library; the source list is read once it exists.
$(BUILD)/liblvgl.a: $(LVGL)/lvgl.h lv_conf.h
	rm -rf $(BUILD)/lvgl-obj && mkdir -p $(BUILD)/lvgl-obj
	cd $(BUILD)/lvgl-obj && find ../../$(LVGL)/src -name '*.c' -print0 | \
		xargs -0 -P"$$(nproc 2>/dev/null || echo 4)" -n 16 \
		$(CC) $(CFLAGS) -w -DLV_CONF_INCLUDE_SIMPLE -I../.. -I../../$(LVGL) -c
	ar rcs $@ $(BUILD)/lvgl-obj/*.o

$(BUILD)/render: render.c $(UI_SRCS) $(BUILD)/liblvgl.a lv_conf.h stub/esp_timer.h ../../version.txt
	$(CC) $(CFLAGS) -Wall $(CPPFLAGS) -o $@ render.c $(UI_SRCS) $(BUILD)/liblvgl.a -lm

$(BUILD)/stamp: $(BUILD)/render
	rm -f $(BUILD)/*.ppm
	$(BUILD)/render $(BUILD)
	touch $@

# Round panel: everything outside the 480 px circle becomes transparent.
$(OUT)/%.png: $(BUILD)/stamp
	mkdir -p $(OUT)
	magick $(BUILD)/$*.ppm \
		\( -size 480x480 xc:black -fill white -draw 'circle 239.5,239.5 239.5,0' \) \
		-alpha off -compose CopyOpacity -composite -strip $@

# The four menu pages side by side, for the top of the README.
$(OUT)/menu.png: $(OUT)/menu-lights.png $(OUT)/menu-fan.png $(OUT)/menu-blinds.png $(OUT)/menu-sound.png
	magick $^ -background none -splice 24x0 +append -chop 24x0 -strip $@

clean:
	rm -rf $(BUILD)
