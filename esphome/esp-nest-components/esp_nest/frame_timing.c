#include "frame_timing.h"

#include <string.h>

bool frame_ring_pop(frame_ring_t *r, frame_sample_t *out)
{
    const uint32_t tail = FRAME_TIMING_LOAD(r->tail, relaxed);
    const uint32_t head = FRAME_TIMING_LOAD(r->head, acquire);
    if (head == tail)
        return false;
    *out = r->slots[tail % FRAME_TIMING_RING_SIZE];
    FRAME_TIMING_STORE(r->tail, tail + 1, release);
    return true;
}

void frame_timing_init(frame_timing_t *ft, int32_t tolerance_us)
{
    memset(ft, 0, sizeof *ft);
    ft->tolerance_us = tolerance_us;
}

static int32_t median(const int32_t *values, int n)
{
    int32_t sorted[FRAME_TIMING_LEARN];
    memcpy(sorted, values, (size_t)n * sizeof sorted[0]);
    for (int i = 1; i < n; i++) {
        const int32_t v = sorted[i];
        int j = i - 1;
        while (j >= 0 && sorted[j] > v) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = v;
    }
    return sorted[n / 2];
}

void frame_timing_feed(frame_timing_t *ft, frame_sample_t s)
{
    if (!ft->have_baseline) {
        /* Learn from on-time frames only: a frame without a wrap has no
         * offset, and the start-up frames are not judged. */
        if (!s.wrapped)
            return;
        ft->learn[ft->learned++] = s.offset_us;
        if (ft->learned == FRAME_TIMING_LEARN) {
            ft->baseline_us = median(ft->learn, FRAME_TIMING_LEARN);
            ft->have_baseline = true;
        }
        return;
    }

    ft->frames++;
    if (!s.wrapped) {
        ft->late_frames++;
        return;
    }
    const int32_t diff = s.offset_us - ft->baseline_us;
    const int32_t dev = diff < 0 ? -diff : diff;
    if (dev > ft->max_dev_us)
        ft->max_dev_us = dev;
    if (dev > ft->tolerance_us)
        ft->late_frames++;
}

int32_t frame_timing_take_max_dev_us(frame_timing_t *ft)
{
    const int32_t dev = ft->max_dev_us;
    ft->max_dev_us = 0;
    return dev;
}
