#pragma once

/*
 * RGB panel frame timing: detects frames whose bounce-buffer stream ran
 * late, the cause of a jumping / shifted picture on the ESP32-S3 RGB LCD.
 *
 * The esp_lcd driver streams the PSRAM framebuffer through two internal-RAM
 * bounce buffers that its GDMA EOF interrupt refills, one bounce buffer
 * (10 lines, ~340 us) at a time. A refill that runs late lets the DMA send
 * a stale bounce buffer (wrong lines on screen for that frame); a missed EOF
 * interrupt shifts the stream by a whole bounce buffer until the driver
 * resynchronises it in a later VSYNC.
 *
 * Measurement, once per frame (nest_panel.cpp, both in ISRs on the core
 * that created the panel):
 *   - the driver's `on_frame_buf_complete` fires from the refill that wraps
 *     the framebuffer position, i.e. at a fixed point of the frame;
 *   - `on_vsync` fires at the end of VSYNC.
 * With the stream on time, the distance between the two (`offset_us`) is
 * the same every frame up to interrupt jitter. A refill that is late by
 * more than `tolerance_us`, a whole missed refill (one bounce period), or a
 * frame with no wrap at all counts as a late frame.
 *
 * The baseline is learned as the median of the first FRAME_TIMING_LEARN
 * frames and then kept: a stream that stays out of phase is the fault
 * itself (a permanently shifted picture), so it keeps counting instead of
 * being re-learned as normal.
 *
 * The samples cross from the ISR to loopTask through the single-producer /
 * single-consumer ring below. Its push is always_inline so that it is
 * compiled into the IRAM callback (CONFIG_LCD_RGB_ISR_IRAM_SAFE: the ISR
 * may run while the flash cache is disabled).
 *
 * Durations are int32 microseconds, timestamps the low 32 bits of
 * esp_timer (differences of unsigned values stay right across the wrap).
 *
 * Pure C11, no ESP-IDF / LVGL / ESPHome dependencies, host-tested in
 * test/host/.
 */

#include <stdbool.h>
#include <stdint.h>

/* The same layout seen from C11 (the module) and C++ (nest_panel). */
#ifdef __cplusplus
#include <atomic>
#define FRAME_TIMING_ATOMIC(T) std::atomic<T>
#define FRAME_TIMING_LOAD(p, mo) (p).load(std::memory_order_##mo)
#define FRAME_TIMING_STORE(p, v, mo) (p).store((v), std::memory_order_##mo)
#else
#include <stdatomic.h>
#define FRAME_TIMING_ATOMIC(T) _Atomic(T)
#define FRAME_TIMING_LOAD(p, mo) atomic_load_explicit(&(p), memory_order_##mo)
#define FRAME_TIMING_STORE(p, v, mo) atomic_store_explicit(&(p), (v), memory_order_##mo)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Frames whose median is the baseline. */
#define FRAME_TIMING_LEARN 16
/* Ring capacity (a power of two): ~1 s of frames at ~58 Hz. */
#define FRAME_TIMING_RING_SIZE 64

/* One frame, as measured at its VSYNC. */
typedef struct {
    bool wrapped;      /* the framebuffer wrapped since the previous VSYNC */
    int32_t offset_us; /* VSYNC minus the last wrap (valid when `wrapped`) */
} frame_sample_t;

/* ISR -> loopTask hand-off. `head` is written by the producer only, `tail`
 * by the consumer only; `dropped` counts pushes onto a full ring. */
typedef struct {
    frame_sample_t slots[FRAME_TIMING_RING_SIZE];
    FRAME_TIMING_ATOMIC(uint32_t) head;
    FRAME_TIMING_ATOMIC(uint32_t) tail;
    FRAME_TIMING_ATOMIC(uint32_t) dropped;
} frame_ring_t;

/* Producer side (one ISR). Never blocks; a full ring drops the sample. */
static inline __attribute__((always_inline)) void frame_ring_push(frame_ring_t *r, frame_sample_t s)
{
    const uint32_t head = FRAME_TIMING_LOAD(r->head, relaxed);
    const uint32_t tail = FRAME_TIMING_LOAD(r->tail, acquire);
    if (head - tail >= FRAME_TIMING_RING_SIZE) {
        FRAME_TIMING_STORE(r->dropped, FRAME_TIMING_LOAD(r->dropped, relaxed) + 1, relaxed);
        return;
    }
    r->slots[head % FRAME_TIMING_RING_SIZE] = s;
    FRAME_TIMING_STORE(r->head, head + 1, release);
}

/* Consumer side (one thread). Returns false when the ring is empty. */
bool frame_ring_pop(frame_ring_t *r, frame_sample_t *out);

/* Analyzer state (consumer thread only). */
typedef struct {
    int32_t tolerance_us;
    int32_t learn[FRAME_TIMING_LEARN];
    uint8_t learned; /* samples in `learn` until the baseline is set */
    bool have_baseline;
    int32_t baseline_us;
    uint32_t frames;      /* judged frames (after the baseline) */
    uint32_t late_frames; /* of which late, since init */
    int32_t max_dev_us;   /* largest |offset - baseline| since the last take */
} frame_timing_t;

/* `tolerance_us`: deviation from the baseline that makes a frame late. */
void frame_timing_init(frame_timing_t *ft, int32_t tolerance_us);

/* One frame. Frames without a wrap are late only once there is a baseline. */
void frame_timing_feed(frame_timing_t *ft, frame_sample_t s);

/* The largest deviation of a frame with a wrap since the previous call,
 * then reset (0 = none; frames without a wrap have no deviation to report,
 * they only count as late). */
int32_t frame_timing_take_max_dev_us(frame_timing_t *ft);

#ifdef __cplusplus
}
#endif
