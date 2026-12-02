#include "nest_panel.h"

#include <atomic>
#include <cstring>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_timer.h"
#include "esphome/core/log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "frame_timing.h"
#include "nest_core.h"

namespace esphome::esp_nest {

static const char *const TAG = "esp_nest.panel";

/* ---- Board pin map (ZX2D10GE01R-V4848, main/board.h@v2.0.1) ---- */
static constexpr int PIN_SPI_MOSI = 41;
static constexpr int PIN_SPI_CLK = 47;
static constexpr int PIN_SPI_CS = 21;
static constexpr int PIN_PCLK = 45;
static constexpr int PIN_VSYNC = 48;
static constexpr int PIN_HSYNC = 40;
static constexpr int PIN_DE = 39;
static constexpr int DATA_PINS[16] = {47, 41, 0,  42, 14,      // B0..B4
                                      8,  13, 18, 12, 11, 17,  // G0..G5
                                      10, 16, 9,  15, 46};     // R0..R4

static constexpr int SPI_CLOCK_HZ = 10 * 1000 * 1000;
static constexpr int PIXEL_CLOCK_HZ = 12 * 1000 * 1000;  // EXPERIMENT: 15 MHz -> 12 MHz (stripes test)
static constexpr int BOUNCE_BUFFER_LINES = 10;
static constexpr int HSYNC_PULSE = 10;
static constexpr int HSYNC_BACK_PORCH = 10;
static constexpr int HSYNC_FRONT_PORCH = 10;
static constexpr int VSYNC_PULSE = 2;
static constexpr int VSYNC_BACK_PORCH = 12;
static constexpr int VSYNC_FRONT_PORCH = 14;
/// Time the panel takes to scan out one bounce buffer (~340 us): a refill
/// later than half of it is a late frame (frame_timing.h).
static constexpr int32_t BOUNCE_PERIOD_US = static_cast<int32_t>(
    int64_t{BOUNCE_BUFFER_LINES} * (PANEL_H_RES + HSYNC_PULSE + HSYNC_BACK_PORCH + HSYNC_FRONT_PORCH) * 1000000 /
    PIXEL_CLOCK_HZ);

/* ---- ST7701S commands ---- */
static constexpr uint8_t CMD_SWRESET = 0x01;
static constexpr uint8_t CMD_SLPOUT = 0x11;
static constexpr uint8_t CMD_DISPON = 0x29;
static constexpr uint8_t CMD_MADCTL = 0x36;
static constexpr uint8_t CMD_COLMOD = 0x3A;
static constexpr uint8_t CMD_SDIR = 0xC7;  // command bank 0x10
static constexpr uint8_t CMD_BANK_SELECT = 0xFF;
static constexpr uint8_t SDIR_SOURCE_REVERSE = 0x04;

/* Native init sequence (main/screen.c@v2.0.1 st7701s_init_sequence), up to the
 * point where SDIR is written; {cmd, len, data...}. */
struct InitCmd {
  uint8_t cmd;
  uint8_t len;
  uint8_t data[16];
};
static const InitCmd INIT_SEQ[] = {
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x13}},
    {0xEF, 1, {0x08}},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x10}},
    {0xC0, 2, {0x3B, 0x00}},
    {0xC1, 2, {0x0B, 0x02}},
    {0xC2, 2, {0x07, 0x02}},
    {0xCC, 1, {0x10}},
    {0xCD, 1, {0x08}},  // RGB565
    // Positive / negative gamma
    {0xB0, 16, {0x00, 0x11, 0x16, 0x0E, 0x11, 0x06, 0x05, 0x09, 0x08, 0x21, 0x06, 0x13, 0x10, 0x29, 0x31, 0x18}},
    {0xB1, 16, {0x00, 0x11, 0x16, 0x0E, 0x11, 0x07, 0x05, 0x09, 0x09, 0x21, 0x05, 0x13, 0x11, 0x2A, 0x31, 0x18}},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x11}},
    {0xB0, 1, {0x6D}},
    {0xB1, 1, {0x37}},
    {0xB2, 1, {0x81}},
    {0xB3, 1, {0x80}},
    {0xB5, 1, {0x43}},
    {0xB7, 1, {0x85}},
    {0xB8, 1, {0x20}},
    {0xC1, 1, {0x78}},
    {0xC2, 1, {0x78}},
    {0xD0, 1, {0x88}},
    {0xE0, 3, {0x00, 0x00, 0x02}},
    {0xE1, 11, {0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20}},
    {0xE2, 13, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0xE3, 4, {0x00, 0x00, 0x11, 0x00}},
    {0xE4, 2, {0x22, 0x00}},
    {0xE5, 16, {0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0xE6, 4, {0x00, 0x00, 0x11, 0x00}},
    {0xE7, 2, {0x22, 0x00}},
    {0xE8, 16, {0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0xEB, 7, {0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}},
    {0xED, 16, {0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF, 0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF}},
    {0xEF, 6, {0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F}},
    {0xFF, 5, {0x77, 0x01, 0x00, 0x00, 0x13}},
    {0xEF, 1, {0x08}},
};

static uint16_t *s_fb = nullptr;
static bool s_hw_mirror_x = true;

/* ---- 9-bit SPI: bit 8 = D/C (0 command, 1 data) ---- */

static esp_err_t spi_write9(spi_device_handle_t spi, uint16_t word) {
  spi_transaction_ext_t t = {};
  t.base.flags = SPI_TRANS_VARIABLE_CMD;
  t.base.cmd = word;
  t.command_bits = 9;
  return spi_device_transmit(spi, reinterpret_cast<spi_transaction_t *>(&t));
}

static esp_err_t lcd_cmd(spi_device_handle_t spi, uint8_t cmd, const uint8_t *data, size_t len) {
  ESP_RETURN_ON_ERROR(spi_write9(spi, cmd), TAG, "command 0x%02X", cmd);
  for (size_t i = 0; i < len; i++)
    ESP_RETURN_ON_ERROR(spi_write9(spi, 0x100 | data[i]), TAG, "data of command 0x%02X", cmd);
  return ESP_OK;
}

static esp_err_t send_init_sequence(spi_device_handle_t spi, bool hw_mirror_x) {
  // Known register state first: the panel survives MCU resets.
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_SWRESET, nullptr, 0), TAG, "SWRESET");
  vTaskDelay(pdMS_TO_TICKS(120));

  for (const auto &c : INIT_SEQ)
    ESP_RETURN_ON_ERROR(lcd_cmd(spi, c.cmd, c.data, c.len), TAG, "init sequence");

  // SDIR lives in command bank 0x10; it is written in both modes so the
  // result never depends on what an earlier firmware left in the panel.
  const uint8_t bank_10[] = {0x77, 0x01, 0x00, 0x00, 0x10};
  const uint8_t sdir[] = {static_cast<uint8_t>(hw_mirror_x ? SDIR_SOURCE_REVERSE : 0x00)};
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_BANK_SELECT, bank_10, sizeof bank_10), TAG, "bank 0x10");
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_SDIR, sdir, sizeof sdir), TAG, "SDIR");

  const uint8_t bank_off[] = {0x77, 0x01, 0x00, 0x00, 0x00};
  const uint8_t madctl[] = {0x00};
  const uint8_t colmod[] = {0x66};  // RGB666 on the RGB interface (native)
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_BANK_SELECT, bank_off, sizeof bank_off), TAG, "bank off");
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_MADCTL, madctl, sizeof madctl), TAG, "MADCTL");
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_COLMOD, colmod, sizeof colmod), TAG, "COLMOD");
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_SLPOUT, nullptr, 0), TAG, "SLPOUT");
  vTaskDelay(pdMS_TO_TICKS(120));
  ESP_RETURN_ON_ERROR(lcd_cmd(spi, CMD_DISPON, nullptr, 0), TAG, "DISPON");
  vTaskDelay(pdMS_TO_TICKS(20));
  return ESP_OK;
}

/// Drives the controller's SPI chip select high (inactive) for good.
///
/// SPI CLK and MOSI are RGB data bits B0 / B1 once the panel streams, so
/// they toggle at the pixel clock all the time. Releasing the bus leaves
/// CS as an input with only the weak internal pull-up (spi_bus_remove_device
/// -> gpio_reset_pin); a glitch coupled onto it from the neighbouring data
/// lines selects the ST7701S, which then takes pixel data for 9-bit
/// commands and rewrites its own registers: bands of stale, shifted or
/// vertically mirrored lines that come and go with the picture, and that
/// an MCU restart cures only until the next glitch. Espressif's 3-wire SPI
/// panel IO for these shared-pin panels keeps CS inactive for the same
/// reason (esp_lcd_panel_io_3wire_spi: flags.del_keep_cs_inactive).
///
/// The level is set before the direction, so the pin never drives low.
static esp_err_t hold_cs_inactive() {
  ESP_RETURN_ON_ERROR(gpio_set_level(static_cast<gpio_num_t>(PIN_SPI_CS), 1), TAG, "CS level");
  gpio_config_t cs = {};
  cs.pin_bit_mask = 1ULL << PIN_SPI_CS;
  cs.mode = GPIO_MODE_OUTPUT;
  cs.pull_up_en = GPIO_PULLUP_ENABLE;
  cs.pull_down_en = GPIO_PULLDOWN_DISABLE;
  cs.intr_type = GPIO_INTR_DISABLE;
  ESP_RETURN_ON_ERROR(gpio_config(&cs), TAG, "CS output");
  return gpio_set_level(static_cast<gpio_num_t>(PIN_SPI_CS), 1);
}

static esp_err_t controller_init_over_spi(bool hw_mirror_x) {
  spi_bus_config_t bus = {};
  bus.sclk_io_num = PIN_SPI_CLK;
  bus.mosi_io_num = PIN_SPI_MOSI;
  bus.miso_io_num = -1;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 64;
  ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED), TAG, "SPI bus");

  spi_device_interface_config_t dev = {};
  dev.clock_speed_hz = SPI_CLOCK_HZ;
  dev.mode = 0;
  dev.spics_io_num = PIN_SPI_CS;
  dev.queue_size = 1;
  spi_device_handle_t spi = nullptr;
  esp_err_t err = spi_bus_add_device(SPI2_HOST, &dev, &spi);
  if (err == ESP_OK) {
    err = send_init_sequence(spi, hw_mirror_x);
    spi_bus_remove_device(spi);
  } else {
    ESP_LOGE(TAG, "SPI device: %s", esp_err_to_name(err));
  }
  // The init pins double as RGB data pins: always release the bus.
  spi_bus_free(SPI2_HOST);
  const esp_err_t cs_err = hold_cs_inactive();
  return err != ESP_OK ? err : cs_err;
}

/* ---- Frame timing (frame_timing.h) ----
 * Both callbacks run in the panel's interrupts (IRAM, CONFIG_LCD_RGB_ISR_
 * IRAM_SAFE) and touch only the DRAM statics below. A 32-bit timestamp is
 * read and written whole even if the two interrupts nest. */
static frame_ring_t s_frame_ring;
static volatile uint32_t s_last_wrap_us = 0;
static volatile bool s_wrapped = false;
static std::atomic<bool> s_frame_timing_on{false};

static IRAM_ATTR bool on_frame_buf_complete(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *) {
  s_last_wrap_us = static_cast<uint32_t>(esp_timer_get_time());
  s_wrapped = true;
  return false;
}

static IRAM_ATTR bool on_vsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *) {
  const uint32_t now_us = static_cast<uint32_t>(esp_timer_get_time());
  const bool wrapped = s_wrapped;
  s_wrapped = false;
  frame_ring_push(&s_frame_ring, frame_sample_t{wrapped, static_cast<int32_t>(now_us - s_last_wrap_us)});
  return false;
}

bool panel_frame_timing_active() { return s_frame_timing_on.load(std::memory_order_acquire); }

int32_t panel_late_frame_tolerance_us() { return BOUNCE_PERIOD_US / 2; }

bool panel_take_frame_sample(frame_sample_t *out) { return frame_ring_pop(&s_frame_ring, out); }

uint32_t panel_frame_samples_dropped() { return FRAME_TIMING_LOAD(s_frame_ring.dropped, relaxed); }

static esp_err_t rgb_panel_init() {
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.data_width = 16;
  cfg.clk_src = LCD_CLK_SRC_PLL160M;
  cfg.pclk_gpio_num = PIN_PCLK;
  cfg.vsync_gpio_num = PIN_VSYNC;
  cfg.hsync_gpio_num = PIN_HSYNC;
  cfg.de_gpio_num = PIN_DE;
  cfg.disp_gpio_num = -1;
  for (int i = 0; i < 16; i++)
    cfg.data_gpio_nums[i] = DATA_PINS[i];
  cfg.timings.pclk_hz = PIXEL_CLOCK_HZ;
  cfg.timings.h_res = PANEL_H_RES;
  cfg.timings.v_res = PANEL_V_RES;
  cfg.timings.hsync_pulse_width = HSYNC_PULSE;
  cfg.timings.hsync_back_porch = HSYNC_BACK_PORCH;
  cfg.timings.hsync_front_porch = HSYNC_FRONT_PORCH;
  cfg.timings.vsync_pulse_width = VSYNC_PULSE;
  cfg.timings.vsync_back_porch = VSYNC_BACK_PORCH;
  cfg.timings.vsync_front_porch = VSYNC_FRONT_PORCH;
  cfg.num_fbs = 1;
  cfg.bounce_buffer_size_px = BOUNCE_BUFFER_LINES * PANEL_H_RES;
  cfg.flags.fb_in_psram = 1;

  esp_lcd_panel_handle_t panel = nullptr;
  ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, &panel), TAG, "RGB panel");

  esp_err_t ret = ESP_OK;
  void *fb = nullptr;
  ESP_GOTO_ON_ERROR(esp_lcd_panel_reset(panel), fail, TAG, "RGB panel reset");
  ESP_GOTO_ON_ERROR(esp_lcd_panel_init(panel), fail, TAG, "RGB panel init");
  ESP_GOTO_ON_ERROR(esp_lcd_rgb_panel_get_frame_buffer(panel, 1, &fb), fail, TAG, "frame buffer");
  s_fb = static_cast<uint16_t *>(fb);
  {
    // Diagnostics only: the panel works without them.
    esp_lcd_rgb_panel_event_callbacks_t cbs = {};
    cbs.on_vsync = on_vsync;
    cbs.on_frame_buf_complete = on_frame_buf_complete;
    const esp_err_t err = esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, nullptr);
    if (err == ESP_OK) {
      s_frame_timing_on.store(true, std::memory_order_release);
    } else {
      ESP_LOGW(TAG, "Frame timing callbacks: %s (late-frame diagnostics off)", esp_err_to_name(err));
    }
  }
  return ESP_OK;

fail:
  esp_lcd_panel_del(panel);
  return ret;
}

esp_err_t panel_init(bool hw_mirror_x) {
  NEST_ASSERT_UI_TASK(ESP_ERR_INVALID_STATE);
  s_hw_mirror_x = hw_mirror_x;
  ESP_RETURN_ON_ERROR(controller_init_over_spi(hw_mirror_x), TAG, "ST7701S init");
  ESP_RETURN_ON_ERROR(rgb_panel_init(), TAG, "RGB panel");
  ESP_LOGI(TAG, "ST7701S %dx%d up, 180 degrees via %s", static_cast<int>(PANEL_H_RES), static_cast<int>(PANEL_V_RES),
           hw_mirror_x ? "SDIR + row flip" : "per-pixel copy");
  return ESP_OK;
}

/// Time spent copying rendered areas into the framebuffer (nest_ui only).
static int64_t s_flush_time_us = 0;

int64_t panel_take_flush_time_us() {
  const int64_t t = s_flush_time_us;
  s_flush_time_us = 0;
  return t;
}

void panel_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
  const int64_t start_us = esp_timer_get_time();
  const int32_t w = lv_area_get_width(area);
  const int32_t h = lv_area_get_height(area);
  const auto *src = reinterpret_cast<const uint16_t *>(px_map);
  for (int32_t y = 0; y < h; y++) {
    uint16_t *dst_row = s_fb + (PANEL_V_RES - 1 - (area->y1 + y)) * PANEL_H_RES;
    const uint16_t *src_row = src + y * w;
    if (s_hw_mirror_x) {
      // The panel mirrors X itself: copy the row as is, rows bottom-up.
      std::memcpy(dst_row + area->x1, src_row, w * sizeof(uint16_t));
    } else {
      const int32_t dst_x = PANEL_H_RES - 1 - area->x1;
      for (int32_t x = 0; x < w; x++)
        dst_row[dst_x - x] = src_row[x];
    }
  }
  s_flush_time_us += esp_timer_get_time() - start_us;
  lv_display_flush_ready(disp);
}

}  // namespace esphome::esp_nest
