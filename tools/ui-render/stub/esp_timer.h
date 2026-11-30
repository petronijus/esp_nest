#pragma once

/* Host stand-in for ESP-IDF's esp_timer: the renderer's simulated clock
 * (render.c), so animations finish deterministically. */

#include <stdint.h>

int64_t esp_timer_get_time(void); /* microseconds */
