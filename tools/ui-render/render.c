/*
 * Host UI renderer: runs the firmware's own UI (nest_ui.c, its fonts and
 * glow images) on LVGL 9.6 on the build machine and writes each screen as
 * a 480x480 PPM, in the logical orientation (the 180-degree turn of the
 * device is the panel's business, not the UI's).
 *
 * The clock is simulated: every screen is captured after its animations
 * have run to the end, so the output is deterministic.
 *
 * Usage: render <output-dir>   (see Makefile: `make -C tools/ui-render`)
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"
#include "nest_c.h"
#include "nest_ui.h"
#include "status_line.h"

#define W 480
#define H 480

#ifndef NEST_VERSION
#error "NEST_VERSION (version.txt) must be defined by the Makefile"
#endif

/* ---- Simulated clock ---- */

static int64_t s_now_us = 1000000; /* not 0: the UI treats 0 as "never" in places */

int64_t esp_timer_get_time(void) { return s_now_us; }

static uint32_t tick_ms(void) { return (uint32_t)(s_now_us / 1000); }

/* ---- Services nest_ui.c expects from nest_core / nest_led_ring ---- */

void nest_log_c(int level, const char *tag, int line, const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    fprintf(stderr, "[%d][%s:%d] ", level, tag, line);
    vfprintf(stderr, format, ap);
    fputc('\n', stderr);
    va_end(ap);
}

bool nest_on_ui_task(void) { return true; }

void ui_led_feedback(bool turned_on) { (void)turned_on; }

/* ---- Display ---- */

static uint16_t s_fb[W * H];
static uint8_t s_draw_buf[W * H * 2] __attribute__((aligned(64)));

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    const int32_t w = lv_area_get_width(area);
    const uint16_t *src = (const uint16_t *)px_map;
    for (int32_t y = area->y1; y <= area->y2; y++)
        memcpy(&s_fb[y * W + area->x1], &src[(y - area->y1) * w], (size_t)w * 2);
    lv_display_flush_ready(disp);
}

/* Runs the UI for `ms` of simulated time in 5 ms steps (the firmware's
 * loop: pending values, then the LVGL timers). */
static void run_for(int ms)
{
    for (int t = 0; t < ms; t += 5) {
        s_now_us += 5000;
        ui_process_pending();
        lv_timer_handler();
    }
}

static int write_ppm(const char *dir, const char *name)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);

    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        perror(path);
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        const uint16_t c = s_fb[i];
        /* RGB565 -> RGB888 with bit replication (exact for 0 and full). */
        const uint8_t r5 = (uint8_t)(c >> 11), g6 = (uint8_t)((c >> 5) & 0x3F), b5 = (uint8_t)(c & 0x1F);
        const uint8_t rgb[3] = {(uint8_t)((r5 << 3) | (r5 >> 2)), (uint8_t)((g6 << 2) | (g6 >> 4)),
                                (uint8_t)((b5 << 3) | (b5 >> 2))};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("%s\n", path);
    return 0;
}

static void go_to_page(int page)
{
    for (int guard = 0; ui_get_current_page() != page && guard < 8; guard++) {
        ui_encoder_navigate(-1); /* clockwise: the next page */
        run_for(1000);
    }
    if (ui_get_current_page() != page) {
        fprintf(stderr, "cannot reach page %d\n", page);
        exit(1);
    }
}

/* Menu page `page`, then its detail screen, then back to the menu. The
 * blinds detail takes a short press for its target selection and exits on
 * a long press; the others exit on a short press (a long press would
 * toggle the light / fan there). */
static int shoot_page(const char *dir, int page, const char *menu_name, const char *detail_name)
{
    go_to_page(page);
    if (write_ppm(dir, menu_name) != 0)
        return -1;
    ui_encoder_press();
    run_for(1500);
    if (!ui_is_detail_mode()) {
        fprintf(stderr, "page %d did not open its detail screen\n", page);
        return -1;
    }
    if (write_ppm(dir, detail_name) != 0)
        return -1;
    if (page == 2)
        ui_encoder_long_press();
    else
        ui_encoder_press();
    run_for(1500);
    if (ui_is_detail_mode()) {
        fprintf(stderr, "page %d did not leave its detail screen\n", page);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output-dir>\n", argv[0]);
        return 2;
    }
    const char *dir = argv[1];

    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, s_draw_buf, NULL, sizeof s_draw_buf, LV_DISPLAY_RENDER_MODE_PARTIAL);

    /* Example state: generic labels and a documentation address
     * (RFC 5737), never the real installation's. */
    nest_ui_set_blinds_labels("Left", "Right");
    ui_init();
    char status[64];
    status_line_format(status, sizeof status, true, 0xC000020Au /* 192.0.2.10 */, true, NEST_VERSION);
    ui_set_status(status);
    ui_set_brightness(70);
    ui_set_fan_level(2);
    ui_set_blinds_pos(0, 2);
    ui_set_blinds_pos(1, 5);
    run_for(2000);

    if (shoot_page(dir, 0, "menu-lights", "detail-lights") != 0 ||
        shoot_page(dir, 1, "menu-fan", "detail-fan") != 0 ||
        shoot_page(dir, 2, "menu-blinds", "detail-blinds") != 0 ||
        shoot_page(dir, 3, "menu-sound", "detail-sound") != 0)
        return 1;
    return 0;
}
