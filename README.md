<div align="center">

# 🎛️ ESP&nbsp;Nest

### A round smart-home knob for the living room. Turn, press, done.

[![release](https://img.shields.io/github/v/release/petronijus/esp_nest?sort=semver&color=8957e5&label=release)](https://github.com/petronijus/esp_nest/releases)
[![ESPHome](https://img.shields.io/badge/ESPHome-2026.11.1-18bcf2?logo=esphome&logoColor=white)](https://esphome.io)
[![LVGL](https://img.shields.io/badge/UI-LVGL%209.6-e8401c)](https://lvgl.io)
[![chip](https://img.shields.io/badge/SoC-ESP32--S3%20·%208%20MB%20PSRAM-informational)](#-hardware)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-native%20API%20·%20MQTT-41bdf5?logo=homeassistant&logoColor=white)](#-how-it-talks)
[![license](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

A 2.1" round display on a rotary knob that runs the living room:
**zigbee2mqtt lights**, the **fan**, **stereo volume** and **motorised
blinds**, straight over MQTT, with its own settings and diagnostics in
**Home Assistant**. Four colour-coded pages, a breathing **13-LED ring**,
encrypted OTA, and a UI that is pure LVGL on an ESP32-S3.

[**Install**](#-install-in-home-assistant) · [**Releases**](https://github.com/petronijus/esp_nest/releases) · [**Changelog**](CHANGELOG.md) · [**How it works**](#-how-it-talks)

<br>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ui/anim-menu-dark.gif">
  <img src="docs/images/ui/anim-menu-light.gif" width="400" alt="Turning the knob through the four menu pages: Lights, Fan, Blinds, Sound">
</picture>

</div>

---

## ✨ What it is

A Panlee round-display board (ESP32-S3, 480×480 IPS) turned into the one
control the room needs. Turn the knob to pick a function: the arc sweeps to
the next page, the title cross-fades, the glow and the LED ring change
colour. **Press** to open the page, **turn** to set it, **press** again to go
back. A **long press** on the menu toggles the light or the fan without
opening anything.

No hub in between: the knob speaks zigbee2mqtt's and the other devices'
MQTT topics directly and stays in sync when something else changes them.
Its own entities (screen brightness, dim level, idle timeout, LED ring,
diagnostics) live in Home Assistant through ESPHome's native API.

> Every image on this page is rendered from the firmware's own UI code, not
> drawn: see [UI renders](#-ui-renders).

---

## 🎬 The screens

<table>
<tr>
<td align="center" width="50%">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ui/anim-lights-dark.gif">
  <img src="docs/images/ui/anim-lights-light.gif" width="220" alt="Lights: turning sets the brightness">
</picture>
<br><b>💡 Lights</b><br>
<sub>Turn for brightness in 2 % steps · long press toggles on / off</sub>
</td>
<td align="center" width="50%">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ui/anim-fan-dark.gif">
  <img src="docs/images/ui/anim-fan-light.gif" width="220" alt="Fan: turning steps through the speeds">
</picture>
<br><b>🌀 Fan</b> <sub>(the page is called <i>Fiiuuu</i>)</sub><br>
<sub>Off · low · medium · high · long press toggles</sub>
</td>
</tr>
<tr>
<td align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ui/anim-blinds-dark.gif">
  <img src="docs/images/ui/anim-blinds-light.gif" width="220" alt="Blinds: turning lowers and raises the selected group">
</picture>
<br><b>🪟 Blinds</b><br>
<sub>Two groups · press switches the group · turn opens / closes in 7 steps · long press exits</sub>
</td>
<td align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ui/anim-sound-dark.gif">
  <img src="docs/images/ui/anim-sound-light.gif" width="220" alt="Sound: turning sends volume up and down">
</picture>
<br><b>🔊 Sound</b><br>
<sub>Stereo volume up / down, sent as IR through Home Assistant</sub>
</td>
</tr>
</table>

---

## 🎯 What works

| Feature | Status | Notes |
|---|:---:|---|
| 💡 **Lights** (zigbee2mqtt group) | ✅ | brightness and on / off; eventually consistent with every other controller ([light sync](#-light-sync-design)) |
| 🌀 **Fan** | ✅ | four levels on a retained text topic |
| 🪟 **Blinds** | ✅ | two groups of three ESPHome `time_based` covers behind a CC1101 bridge; position read back as the group average |
| 🔊 **Stereo volume** | ✅ | stateless UP / DOWN; an HA automation turns it into NEC IR codes |
| 🌈 **LED ring** (13× WS2812) | ✅ | breathes in the page colour, follows the brightness on Lights, swells / blinks to confirm a long press |
| 🌙 **Idle dimming** | ✅ | dims after 30 s (0–600 s, set in HA), wakes on the first turn or press |
| 🏠 **Home Assistant entities** | ✅ | screen brightness, dim brightness, idle timeout, LED ring, restart; WiFi, uptime, free heap, IP |
| 🩺 **Display late frames** | ✅ | counts frames where the RGB stream fell behind, the trace of a jumping picture ([details](esphome/README.md#display-late-frames-diagnostic-2026-11-30)) |
| 🔐 **Encrypted OTA + safe mode** | ✅ | native API and OTA encrypted, web server behind basic auth, fallback AP after 10 min without WiFi |
| 🔁 **Migration and rollback** | ✅ | the native firmware's device moves to ESPHome over the network and back, partition table untouched |
| 🔌 **USB flashing on Linux** | ⚠️ | the CH343 bridge rejects esptool's reset ioctl; flash over the network or from macOS / Windows |

---

## 🧭 How it talks

```mermaid
flowchart LR
    K((🎛️ ESP Nest<br/>knob)) <-->|MQTT topics| B{{MQTT<br/>broker}}
    B <--> Z[zigbee2mqtt<br/>💡 light group]
    B <--> F[🌀 fan<br/>retained level]
    B <--> C[CC1101 bridge<br/>🪟 2 × 3 blinds]
    B -->|UP / DOWN| A[HA automation] -->|NEC IR| S([🔊 stereo])
    K <-->|ESPHome native API| H([🏠 Home Assistant<br/>settings · diagnostics])
    Z <-->|MQTT discovery| H

    style K fill:#8957e5,stroke:#8957e5,color:#fff
    style H fill:#41bdf5,stroke:#41bdf5,color:#000
```

**No middleman:** Home Assistant ↔ zigbee2mqtt via MQTT discovery, the knob ↔
the devices directly via their topics. The knob's own entities reach Home
Assistant through the native API. External topic names are package
substitutions (`topic_*`, `blinds_*` in
[`esphome/esp-nest.yaml`](esphome/esp-nest.yaml)); the defaults are generic,
set them in your device YAML.

- **Lights:** `zigbee2mqtt/<group>` state / `set` / `get`
- **Fan:** retained text topic (`Off` / `low` / `medium` / `high`)
- **Stereo volume:** stateless `UP` / `DOWN` topic
- **Blinds:** per-cover `position/state` read-back + a group broadcast for full open / close

### 🔄 Light sync design

> Read before touching `light_sync.c`.

Echoes of our own `/set` publishes are indistinguishable from external
commands on the state topic. Do **not** reintroduce value-comparison echo
detection: it was tried and caused brightness jump-backs and stuck ON
states. Current design
([`light_sync.h`](esphome/esp-nest-components/esp_nest/light_sync.h), pure
logic, host-tested):

1. Local changes throttled to one publish / 300 ms.
2. Every publish (re)opens a 1.5 s **authority window**; all incoming state
   messages inside it are dropped.
3. When the window closes, one `/get` resync is emitted; from then on
   incoming state is applied unconditionally (`state` wins over
   `brightness`).

zigbee2mqtt is the single source of truth; the knob is eventually
consistent even when changes race the window.

---

## 🔩 Hardware

| Part | Detail |
|---|---|
| Board | Panlee **ZX2D10GE01R-V4848**: ESP32-S3, 16 MB flash, 8 MB octal PSRAM |
| Display | 2.1" round IPS 480×480, ST7701S (9-bit SPI init, then 16-bit parallel RGB) |
| Input | MT8901 rotary encoder (PCNT) + push button |
| LED ring | 13× WS2812 |

The SPI init pins double as RGB data pins: the bus is freed after the
ST7701S init sequence. The board is mounted upside down; the panel mirrors
X and the flush reverses the row order. The panel has no reset line, so its
registers survive MCU resets and every init starts with a software reset.

**Firmware:** ESPHome (WiFi, native API, encrypted OTA, safe mode, web
server) plus the `esp_nest` external component (ST7701S display pipeline,
LVGL 9.6 UI on its own core, LED ring, MQTT logic). Architecture, module
map and rendering performance: [`esphome/README.md`](esphome/README.md).

---

## 🏠 Install in Home Assistant

1. Put the secrets listed in [`esphome/secrets.example.yaml`](esphome/secrets.example.yaml)
   into Home Assistant's `secrets.yaml`.
2. Create a device in the **ESPHome Device Builder** and paste
   [`esphome/example-device.yaml`](esphome/example-device.yaml) as its YAML;
   set the MQTT topic substitutions to your zigbee2mqtt / ESPHome entity
   names. The package is pinned to a release tag (`@vX.Y.Z`); bump the tag
   to update.
3. **First flash of a device that still runs the native firmware:** build
   the image and send the app image to its OTA endpoint. The device keeps
   its bootloader and partition table:

   ```bash
   curl -F "firmware=@firmware.ota.bin" http://<device-ip>/update
   ```

   Never upload `firmware.factory.bin` this way. From then on, updates are
   ESPHome's encrypted OTA (*Install* in the Device Builder).

A brand-new board needs one USB flash of the factory image (from macOS or
Windows, see the Linux note below).

---

## 🛠 Build locally

```bash
uv tool install esphome==2026.11.1           # same version as the Device Builder
scripts/secrets-decrypt.sh                   # maintainer: writes esphome/secrets.yaml
esphome compile esphome/esp-nest-dev.yaml
esphome upload  esphome/esp-nest-dev.yaml --device <device-ip>
```

Without the private overlay, copy `esphome/secrets.example.yaml` to
`esphome/secrets.yaml`, fill it in, and build `esphome/esp-nest.yaml`
(generic topic defaults) or your own entry that overrides the
substitutions. Layout, guards, the local gate, the migration path and the
way back are in [`esphome/README.md`](esphome/README.md).

> **Maintainer note:** the real secrets are SOPS-encrypted in the private
> overlay (`private/`, a clone of `esp_nest-private`). With the 1Password
> CLI signed in, `./scripts/secrets-decrypt.sh` materializes
> `esphome/secrets.yaml` and the native `secrets.defaults`;
> `./scripts/secrets-edit.sh [native|esphome]` changes one of them.
> Per-machine setup: [`HANDOVER.md`](HANDOVER.md).

> **Linux USB note:** the board's CH343 USB bridge under the `cdc-acm`
> driver rejects the DTR/RTS ioctl esptool uses for bootloader reset
> (`BrokenPipeError`). Flash over the network, or from macOS / Windows.

**Security.** The web server (`/`, `POST /update`) is protected by HTTP
basic auth (`esp_nest_web_*` secrets); native API and OTA are encrypted
with the API key. The fallback access point (after 10 minutes without
WiFi) has a password. Keep the device on a trusted / IoT VLAN anyway.

---

## 🧪 Testing

Pure-logic modules (light / fan / blinds sync, MQTT payloads, input state
machine, backlight policy, frame timing, …) have host-side tests, plain gcc,
no ESP-IDF:

```bash
make -C test/host run    # must end with "=== N test binaries, 0 failed"
```

Any change to `light_sync.c` needs a scenario test, including a regression
test when fixing a sync bug.

The whole local gate (host tests, ESPHome config and compile with the
partition-table check, the Home Assistant remote-package smoke test, the
native ESP-IDF 5.5.3 build in the `espressif/idf:v5.5.3` container, and a
check that no plaintext secrets are tracked) is one command, also run by
the release preflight and by CI on every tag:

```bash
scripts/check.sh            # all steps; or e.g. scripts/check.sh host esphome
```

It needs ESPHome 2026.11.1, Docker or Podman, and (for the dev entry) the
private overlay plus `esphome/secrets.yaml`; see
[`esphome/README.md`](esphome/README.md#local-gate).

---

## 🖼 UI renders

The stills and animations on this page are not mock-ups.
[`tools/ui-render`](tools/ui-render/) compiles the firmware's own `nest_ui.c`,
fonts and glow images against the same LVGL version on the build machine,
drives it with a simulated clock and scripted knob sessions, and writes
every screen and animation to [`docs/images/ui/`](docs/images/ui/). The
GIFs run at 50 fps of simulated time and come in a dark and a light
variant, matted onto GitHub's page colour. After a visible UI change:

```bash
make -C tools/ui-render      # needs a C compiler, git and ImageMagick 7
```

The compiled UI assets (page glow images, pre-rasterized fonts) live as C
arrays in `esphome/esp-nest-components/esp_nest/`; their design sources and
the regeneration commands are in [`assets/`](assets/README.md).

---

## 🗄 Native firmware (legacy)

ESP-IDF 5.5 firmware in `main/` (v2.0.1), kept as the rollback image until
the ESPHome build has soaked. It is not developed further.

```bash
cp secrets.defaults.example secrets.defaults   # fill in WiFi + MQTT credentials
source <esp-idf>/export.sh
idf.py build                                   # output: build/ZX2D10GE01R.bin
```

Its OTA endpoint is unauthenticated (`curl -F "firmware=@…" http://<ip>/update`).
CI release images of the native firmware carry **no credentials**: never
flash one to a device you want to stay online; use a local build with your
`secrets.defaults`.

---

## 📦 Releases

Tags `vX.Y.Z` are cut with the `repo-release` skill and serve as the
remote-package refs Home Assistant builds from. During the transition CI
still attaches the native `*-ota.bin` / `*-factory.bin` images (without
credentials, see above). See [CHANGELOG.md](CHANGELOG.md).

<div align="center">

<sub>Made for one living room · [MIT](LICENSE)</sub>

</div>
