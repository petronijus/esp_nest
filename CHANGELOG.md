# Changelog

All notable changes to ESP Nest. Format follows
[Keep a Changelog](https://keepachangelog.com/), versioning follows
[SemVer](https://semver.org/).

## [Unreleased]

## [4.0.1] - 2026-12-02

### Fixed
- Stripes at the top of the screen that grew, moved and blinked, with parts
  of the picture repeated and mirrored in them. The display controller's
  chip select was left floating after start-up, so the display could take
  picture data for commands and scramble its own settings; it is now held
  inactive for good

## [4.0.0] - 2026-12-01

The ESPHome build has run the knob since 2026-10-11 without a crash, so the
original ESP-IDF firmware it replaced is gone. Nothing changes for a device
built from Home Assistant: the package, its substitutions and its entities
are the same.

### Removed
- **Breaking:** the native ESP-IDF firmware (v2.0.1) and everything that
  built or shipped it. Releases no longer carry firmware binaries; a tag is
  only the package reference the ESPHome Device Builder compiles. The native
  sources remain available in the `v2.0.1` tag
- The migration, rollback and legacy-MQTT-cleanup scripts, which only served
  the move from the native firmware

### Changed
- The README presents key features instead of a status table and no longer
  covers the legacy firmware
- Development needs no Docker or Podman any more: the local gate is
  ESPHome-only

## [3.1.2] - 2026-12-01

### Changed
- The README now shows the knob in motion: animated renders of the menu
  and of every detail screen (dark and light variants), produced from the
  firmware's own UI code by `tools/ui-render`, plus a "What works" overview
  and a diagram of how the knob talks to MQTT and Home Assistant. The
  firmware itself is unchanged

## [3.1.1] - 2026-11-30

### Fixed
- LED ring driver updated to `espressif/led_strip` 3.1.1, whose WS2812 bit
  timing meets the LED datasheet minimums (more reliable colours on the ring)

### Changed
- The README now shows the real UI: every menu page and detail screen,
  rendered from the firmware's own UI code by the new `tools/ui-render`

## [3.1.0] - 2026-11-30

### Added
- Diagnostic sensor **Display Late Frames**: counts the frames since boot in
  which the display's data stream ran late, the cause of a jumping or shifted
  picture. Its history in Home Assistant shows when the picture misbehaved,
  even after a reboot; the log warns for every 10-second window with late frames
- Migration tooling: `scripts/migrate-to-esphome.sh` moves a knob from the
  native firmware to ESPHome over the network, `scripts/rollback-to-native.sh`
  goes back, and `scripts/mqtt-legacy-cleanup.sh` removes the native firmware's
  old MQTT device from Home Assistant

### Changed
- Built with ESPHome 2026.11.1 (ESP-IDF 5.5.6), the version the Home Assistant
  Device Builder now runs; the package requires at least 2026.11.1

## [3.0.0] - 2026-10-11

ESP Nest now runs on ESPHome. Major bump: the firmware platform, the way it is
installed and updated, and how its own entities reach Home Assistant all change.
The native ESP-IDF firmware (v2.0.1) stays buildable as the rollback image for now.

### Added
- ESPHome 2026.9.1 build: an `esp_nest` external component plus a package YAML
  (`esphome/esp-nest.yaml`) that the Home Assistant ESPHome Device Builder builds
  straight from this repository, pinned to a release tag
  (`esphome/example-device.yaml`)
- Encrypted OTA and native-API updates; safe mode after repeated failed boots;
  fallback access point with captive portal after 10 minutes without WiFi
- The device migrates in place over the network: the ESPHome image keeps the
  native partition table and goes in through the native `/update` endpoint;
  the way back works the same way
- Local quality gate `scripts/check.sh` (secrets, host tests, ESPHome config and
  compile, partition-table check, HA package smoke test, native build in the
  ESP-IDF container), also run on every release tag in CI
- Per-machine setup guide (`HANDOVER.md`) and a render benchmark mode for
  performance work

### Changed
- The knob's own entities (screen brightness, dim level, idle timeout, LED ring,
  diagnostics) reach Home Assistant through ESPHome's native API instead of MQTT
  discovery; external devices (lights, fan, stereo volume, blinds) stay on direct
  MQTT with unchanged topics, payloads and light-sync behaviour
- External MQTT topics and blinds labels are package substitutions; blinds labels
  may now use any printable ASCII and Czech accented letters the font has
- Smoother UI: page transitions render in 45 ms per frame instead of the first
  migrated build's 68 ms (larger draw buffer, LVGL 9.6, glyphs stored ready to
  blend), with pixel-identical output
- The web server and its OTA upload require HTTP basic auth (the native OTA
  endpoint was unauthenticated)

### Fixed
- The display controller is reset on every boot; it has no reset line, so a
  mirror setting left by a previous firmware could flip the picture

## [2.0.1] - 2026-06-14
### Changed
- External MQTT topic names (lights, fan, stereo, blinds) and the two
  on-screen blinds labels are now Kconfig options (`TOPIC_*`) with generic
  defaults instead of hardcoded values — override them in `secrets.defaults`
  (or `idf.py menuconfig`). Removes personal home-topology details from the
  public source and the released binaries; existing devices keep working once
  their real topics are set in `secrets.defaults` before the next build/flash.

## [2.0.0] - 2026-06-12

First public release. Major bump for the UI redesign: the menu grew from two
pages to four and gained two new detail screens.

### Added
- Menu redesigned to 4 color-coded pages (Lights / Fiiuuu / Blinds / Sound)
- Sound detail screen — relative stereo volume over MQTT (bridged to IR by a
  Home Assistant automation)
- Blinds detail screen wired to the CC1101 ESPHome bridge: per-group position
  control with read-back, group broadcast for full open/close
- Long press toggles light/fan directly from menu pages and the fan detail
- Firmware version shown on the status line and in HA discovery (`version.txt`)
- Public-release scaffolding: MIT license, README, `secrets.defaults.example`,
  CI release pipeline (tag → OTA + factory images + checksums)

### Changed
- Light synchronization rewritten as the `light_sync` authority-window state
  machine (pure logic, host-testable, regression-tested) — replaces the
  two-phase echo-suppression heuristics that caused brightness jump-backs

## [1.0.0] - 2026-02-28

Initial stable firmware; in daily living-room use since February 2026.
No prebuilt binaries for this historic release — build from source.

### Added
- ST7701S round 480×480 display bring-up (9-bit SPI init → 16-bit RGB) with
  LVGL, software 180° rotation, backlight PWM with idle dimming
- Rotary-encoder menu navigation with animated page transitions, brightness
  and fan detail screens, WS2812 ring breathing in the page color
- WiFi STA with endless reconnect + backoff, periodic status monitoring
- MQTT control of zigbee2mqtt lights and fan, Home Assistant MQTT discovery
  incl. diagnostic sensors
- HTTP OTA updates (`/` form, `POST /update`) on port 80
