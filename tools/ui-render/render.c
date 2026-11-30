/*
 * Host UI renderer: runs the firmware's own UI (nest_ui.c, its fonts and
 * glow images) on LVGL 9.6 on the build machine and writes each screen as
 * a 480x480 PPM, in the logical orientation (the 180-degree turn of the
 * device is the panel's business, not the UI's).
 *
 * The clock is simulated, so the output is deterministic:
 *   - stills: every menu page and detail screen, captured after its
 *     animations have run to the end (<dir>/<name>.ppm);
 *   - recordings: scripted knob sessions (turns, presses) sampled every
 *     FRAME_MS of simulated time. Only frames that differ from the previous
 *     one are written (<dir>/<name>/NNNN.ppm); <dir>/<name>.txt lists them
 *     as "<delay in 1/100 s> <path>" for make-gif.sh.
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
/* Flushes since the last recorded frame: zero means the screen is unchanged. */
static int s_flushes = 0;

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    const int32_t w = lv_area_get_width(area);
    const uint16_t *src = (const uint16_t *)px_map;
    for (int32_t y = area->y1; y <= area->y2; y++)
        memcpy(&s_fb[y * W + area->x1], &src[(y - area->y1) * w], (size_t)w * 2);
    s_flushes++;
    lv_display_flush_ready(disp);
}

static int write_fb(const char *path)
{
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
    if (fclose(f) != 0) {
        perror(path);
        return -1;
    }
    return 0;
}

/* ---- Recording ---- */

/* One recorded frame per 20 ms of simulated time (50 fps, the finest step
 * a GIF delay can express reliably in browsers). */
#define FRAME_MS 20

static struct {
    bool on;
    char dir[480];
    FILE *list;
    int frames;        /* frames written */
    char pending[512]; /* the last written frame, its delay still open */
    int pending_ms;    /* how long it has been on screen */
    int since_tick_ms; /* simulated time since the last frame tick */
} s_rec;

static void rec_close_pending(void)
{
    if (s_rec.pending[0] != '\0')
        fprintf(s_rec.list, "%d %s\n", (s_rec.pending_ms + 5) / 10, s_rec.pending);
    s_rec.pending[0] = '\0';
    s_rec.pending_ms = 0;
}

/* A frame tick: write the screen if it changed, else extend the last one. */
static void rec_tick(void)
{
    lv_refr_now(NULL);
    if (s_flushes == 0 && s_rec.pending[0] != '\0') {
        s_rec.pending_ms += FRAME_MS;
        return;
    }
    s_flushes = 0;
    rec_close_pending();
    snprintf(s_rec.pending, sizeof s_rec.pending, "%s/%04d.ppm", s_rec.dir, s_rec.frames++);
    if (write_fb(s_rec.pending) != 0)
        exit(1);
    s_rec.pending_ms = FRAME_MS;
}

/* Runs the UI for `ms` of simulated time in 5 ms steps (the firmware's
 * loop: pending values, then the LVGL timers), recording while on. */
static void run_for(int ms)
{
    for (int t = 0; t < ms; t += 5) {
        s_now_us += 5000;
        ui_process_pending();
        lv_timer_handler();
        if (s_rec.on && (s_rec.since_tick_ms += 5) >= FRAME_MS) {
            s_rec.since_tick_ms = 0;
            rec_tick();
        }
    }
}

static void rec_begin(const char *out, const char *name)
{
    snprintf(s_rec.dir, sizeof s_rec.dir, "%s/%s", out, name);
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", s_rec.dir, s_rec.dir);
    if (system(cmd) != 0) {
        fprintf(stderr, "cannot create %s\n", s_rec.dir);
        exit(1);
    }
    char list[512];
    snprintf(list, sizeof list, "%s/%s.txt", out, name);
    s_rec.list = fopen(list, "w");
    if (s_rec.list == NULL) {
        perror(list);
        exit(1);
    }
    s_rec.on = true;
    s_rec.frames = 0;
    s_rec.pending[0] = '\0';
    s_rec.since_tick_ms = 0;
    lv_obj_invalidate(lv_screen_active());
    rec_tick();
}

static void rec_end(void)
{
    rec_close_pending();
    fclose(s_rec.list);
    s_rec.on = false;
    printf("%s (%d frames)\n", s_rec.dir, s_rec.frames);
}

/* `count` encoder detents of `diff` (-1 = clockwise), `gap_ms` apart. */
static void turn(int diff, int count, int gap_ms)
{
    for (int i = 0; i < count; i++) {
        ui_encoder_navigate(diff);
        run_for(gap_ms);
    }
}

static void press(int settle_ms)
{
    ui_encoder_press();
    run_for(settle_ms);
}

static void long_press(int settle_ms)
{
    ui_encoder_long_press();
    run_for(settle_ms);
}

static int write_ppm(const char *dir, const char *name)
{
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    s_flushes = 0;
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    if (write_fb(path) != 0)
        return -1;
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

    /* Recordings. Each starts and ends in the same state, so the GIF loops
     * without a jump. CW = diff -1 (next page, more light, faster fan,
     * blinds down, volume up). */
    go_to_page(0);
    rec_begin(dir, "anim-menu");
    run_for(900);
    for (int i = 0; i < 4; i++) {
        turn(-1, 1, 0);
        run_for(1100);
    }
    rec_end();

    rec_begin(dir, "anim-lights"); /* 70 % */
    run_for(500);
    press(900);
    turn(-1, 10, 40); /* -> 90 % */
    run_for(500);
    turn(1, 25, 30); /* -> 40 % */
    run_for(500);
    turn(-1, 15, 40); /* -> 70 % */
    run_for(700);
    press(1000);
    rec_end();

    go_to_page(1);
    rec_begin(dir, "anim-fan"); /* medium */
    run_for(500);
    press(900);
    turn(-1, 3, 60); /* -> high */
    run_for(800);
    turn(1, 9, 60); /* -> off */
    run_for(800);
    turn(-1, 6, 60); /* -> medium */
    run_for(800);
    press(1000);
    rec_end();

    go_to_page(2);
    rec_begin(dir, "anim-blinds"); /* Left 2/6, Right 5/6, Left selected */
    run_for(500);
    press(900);
    turn(-1, 6, 90); /* Left -> 5 */
    run_for(600);
    turn(1, 6, 90); /* Left -> 2 */
    run_for(500);
    press(700); /* select Right */
    turn(1, 6, 90); /* Right -> 2 */
    run_for(600);
    turn(-1, 6, 90); /* Right -> 5 */
    run_for(500);
    press(600); /* back to Left */
    long_press(1000);
    rec_end();

    go_to_page(3);
    rec_begin(dir, "anim-sound");
    run_for(500);
    press(900);
    turn(-1, 8, 160); /* 4x volume up */
    run_for(600);
    turn(1, 8, 160); /* 4x volume down */
    run_for(600);
    press(1000);
    rec_end();
    return 0;
}
