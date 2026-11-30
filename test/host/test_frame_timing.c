/*
 * Host-side tests for the RGB panel frame-timing analyzer and its ISR ->
 * loop ring (esphome/esp-nest-components/esp_nest/frame_timing.c).
 *
 * Build & run:  make -C test/host run
 */

#include <pthread.h>

#include "check.h"
#include "frame_timing.h"

#define TOL 170

static frame_sample_t on(int32_t offset_us)
{
    frame_sample_t s = { true, offset_us };
    return s;
}

static frame_sample_t no_wrap(void)
{
    frame_sample_t s = { false, 0 };
    return s;
}

/* Init and feed FRAME_TIMING_LEARN frames around `base`. */
static void learned(frame_timing_t *ft, int32_t base)
{
    frame_timing_init(ft, TOL);
    for (int i = 0; i < FRAME_TIMING_LEARN; i++)
        frame_timing_feed(ft, on(base + (i % 3) - 1)); /* base-1, base, base+1 */
}

static void test_learning(void)
{
    SCENARIO("the baseline is the median of the first frames; outliers do not move it");
    frame_timing_t ft;
    frame_timing_init(&ft, TOL);

    for (int i = 0; i < FRAME_TIMING_LEARN - 1; i++) {
        /* Two wild outliers among the learning frames. */
        frame_timing_feed(&ft, on(i == 3 ? 5000 : i == 9 ? 10 : 1200));
        CHECK(!ft.have_baseline);
    }
    frame_timing_feed(&ft, no_wrap()); /* not a learning sample */
    CHECK(!ft.have_baseline);
    frame_timing_feed(&ft, on(1200));
    CHECK(ft.have_baseline);
    CHECK_EQ(ft.baseline_us, 1200);
    CHECK_EQ(ft.frames, 0);
    CHECK_EQ(ft.late_frames, 0); /* learning frames are never judged */
}

static void test_on_time(void)
{
    SCENARIO("frames within the tolerance are on time, the boundary included");
    frame_timing_t ft;
    learned(&ft, 1200);
    CHECK_EQ(ft.baseline_us, 1200);

    frame_timing_feed(&ft, on(1200));
    frame_timing_feed(&ft, on(1200 + TOL));
    frame_timing_feed(&ft, on(1200 - TOL));
    CHECK_EQ(ft.frames, 3);
    CHECK_EQ(ft.late_frames, 0);
    CHECK_EQ(frame_timing_take_max_dev_us(&ft), TOL);
}

static void test_late(void)
{
    SCENARIO("a late refill, a missed refill and a frame without a wrap are late");
    frame_timing_t ft;
    learned(&ft, 1200);

    frame_timing_feed(&ft, on(1200 - TOL - 1)); /* wrap refill late: offset shrinks */
    CHECK_EQ(ft.late_frames, 1);
    frame_timing_feed(&ft, on(1200 + 340)); /* one bounce period out of phase */
    CHECK_EQ(ft.late_frames, 2);
    frame_timing_feed(&ft, no_wrap());
    CHECK_EQ(ft.late_frames, 3);
    CHECK_EQ(ft.frames, 3);
    CHECK_EQ(frame_timing_take_max_dev_us(&ft), 340);
    CHECK_EQ(frame_timing_take_max_dev_us(&ft), 0); /* reset by the take */
}

static void test_stuck_out_of_phase(void)
{
    SCENARIO("a stream that stays out of phase keeps counting (never re-learned)");
    frame_timing_t ft;
    learned(&ft, 1200);

    for (int i = 0; i < 1000; i++)
        frame_timing_feed(&ft, on(1200 + 340));
    CHECK_EQ(ft.baseline_us, 1200);
    CHECK_EQ(ft.late_frames, 1000);
}

static void test_wrapped_timestamps(void)
{
    SCENARIO("offsets from 32-bit timestamps stay right across the esp_timer wrap");
    const uint32_t wrap_at = 0xFFFFFF00u;
    const uint32_t vsync_at = wrap_at + 1200u; /* wrapped past zero */
    frame_timing_t ft;
    learned(&ft, 1200);
    frame_timing_feed(&ft, on((int32_t)(vsync_at - wrap_at)));
    CHECK_EQ(ft.late_frames, 0);
}

static void test_ring_order_and_overflow(void)
{
    SCENARIO("the ring keeps order, drops on full and survives index wrap-around");
    static frame_ring_t r; /* zero-initialised */
    frame_sample_t out;

    CHECK(!frame_ring_pop(&r, &out));

    /* Start just below the uint32 wrap of the indices. */
    r.head = r.tail = 0xFFFFFFF0u;
    for (int i = 0; i < FRAME_TIMING_RING_SIZE; i++)
        frame_ring_push(&r, on(i));
    frame_ring_push(&r, on(999)); /* full: dropped */
    CHECK_EQ(r.dropped, 1);

    for (int i = 0; i < FRAME_TIMING_RING_SIZE; i++) {
        CHECK(frame_ring_pop(&r, &out));
        CHECK_EQ(out.offset_us, i);
    }
    CHECK(!frame_ring_pop(&r, &out));
}

/* Two-thread stress: the consumer must see every pushed sample exactly
 * once, in order, or count it as dropped. */
#define STRESS_N 2000000
static frame_ring_t g_ring;
static _Atomic(bool) g_producer_done;

static void *producer(void *arg)
{
    (void)arg;
    for (int32_t i = 0; i < STRESS_N; i++)
        frame_ring_push(&g_ring, on(i));
    atomic_store_explicit(&g_producer_done, true, memory_order_release);
    return NULL;
}

static void test_ring_two_threads(void)
{
    SCENARIO("two-thread stress: in order, nothing duplicated, losses only as drops");
    pthread_t t;
    pthread_create(&t, NULL, producer, NULL);

    int32_t next_min = 0;
    uint32_t received = 0;
    int out_of_order = 0;
    frame_sample_t s;
    for (;;) {
        /* Read the flag before popping: once it is set, an empty ring
         * means everything has been taken. */
        const bool done = atomic_load_explicit(&g_producer_done, memory_order_acquire);
        if (frame_ring_pop(&g_ring, &s)) {
            if (s.offset_us < next_min)
                out_of_order++;
            next_min = s.offset_us + 1;
            received++;
        } else if (done) {
            break;
        }
    }
    pthread_join(t, NULL);

    CHECK_EQ(out_of_order, 0);
    CHECK_EQ(received + atomic_load(&g_ring.dropped), STRESS_N);
}

int main(void)
{
    test_learning();
    test_on_time();
    test_late();
    test_stuck_out_of_phase();
    test_wrapped_timestamps();
    test_ring_order_and_overflow();
    test_ring_two_threads();
    return CHECK_SUMMARY();
}
