# Hatch Baby, Rest, and Rest+ (2nd gen) on ESPHome

> **Fork notice:** This repository (`mikedodo/hatch-baby-esphome`) is a fork of [**redi2001/hatch-rest-esphome**](https://github.com/redi2001/hatch-rest-esphome), extended to add full support for the **Hatch Baby** (`Rest Baby`, `hw_type 6`) alongside the upstream Rest and Rest+ (2nd gen) firmware.

Open firmware for the Hatch Rest+ (HBRESTPLUS2), Rest (HBREST2), and **Hatch Baby** (`Rest Baby`). No account, no cloud: the Hatch runs on your Wi-Fi with a page of its own and, if you want it, Home Assistant. One Rest/Rest+ image serves both 2nd-gen models (`esphome/hatch-release.yaml`), and a dedicated Hatch Baby image (`esphome/hatch-baby-release.yaml` / `esphome/hatch-baby.yaml`) serves the Hatch Baby, installing over Bluetooth without opening the unit.

<img src="docs/images/demo.gif" width="300" alt="The Hatch's own page: set-up, the touch ring, schedules, sounds and settings">

## What it does

- Light, sounds from its card, touch ring, schedules, child lock and clock, all kept and run on the Hatch.
- Wake-up alarms with snooze, sunrise colors, and 16 light effects: Rainbow, Candle, Ocean, Aurora, Sunset, Breathing,
  Twinkle, With the sound, plus Skin to Skin, Silent Drift, Coastal Mist, Infant Massage, Morning Dew, Morning Glory,
  Amethyst, and Cherry Blossom.
- Your own recordings: MP3, WAV, a voice memo or any audio, sent from its page or the Home Assistant card.
- [A web page of its own](docs/web-page.md) for set-up and control.
- Time zone chosen on the page, or taken from Home Assistant or the phone it was set up from.
- Signed updates, on request or nightly. A version that does not prove itself is replaced by the previous one.
- Home Assistant if you want it. A Sendspin player is built in: Music Assistant finds the Hatch by itself and
  plays Spotify, AirPlay or web radio through it.

## Start here

| You want to | Go to |
|---|---|
| Put it on a stock Hatch | [Installing on a stock Hatch](docs/install.md) |
| Use a Hatch that runs it | [Your Hatch](docs/your-hatch.md) |
| Ask something first | [Questions](docs/faq.md) |
| Build or publish the firmware | [Building and releasing](docs/release.md), [esphome/README.md](esphome/README.md) |

## Home Assistant

The Hatch shows up as an ESPHome device. The [Hatch card](https://github.com/redi2001/hatch-rest-card) puts every
Hatch in the house on one dashboard; it reads and saves the touch ring and schedules on the Hatch.

[![Add the Hatch to Home Assistant](https://my.home-assistant.io/badges/config_flow_start.svg)](https://my.home-assistant.io/redirect/config_flow_start/?domain=esphome)
[![Add the Hatch card](https://my.home-assistant.io/badges/marketplace_repository.svg)](https://my.home-assistant.io/redirect/marketplace_repository/?owner=redi2001&repository=hatch-rest-card&category=plugin)

<img src="docs/images/card.png" width="300" alt="The Hatch card in Home Assistant">

Blueprints for your own automations on the buttons:

| Blueprint | |
|---|---|
| Rest+ buttons: tap, hold, double and triple press on all seven | [![Import](https://my.home-assistant.io/badges/blueprint_import.svg)](https://my.home-assistant.io/redirect/blueprint_import/?blueprint_url=https%3A%2F%2Fgithub.com%2Fredi2001%2Fhatch-rest-esphome%2Fblob%2Fhome%2Fblueprints%2Fautomation%2Fhatch-rest-plus-2%2Fbuttons.yaml) |
| Touch ring favorites, for [the original Rest firmware](docs/original-rest-firmware.md#touch-ring-blueprint) | [![Import](https://my.home-assistant.io/badges/blueprint_import.svg)](https://my.home-assistant.io/redirect/blueprint_import/?blueprint_url=https%3A%2F%2Fgithub.com%2Fredi2001%2Fhatch-rest-esphome%2Fblob%2Fhome%2Fblueprints%2Fautomation%2Fhatch-rest%2Ftouch-ring-favorites.yaml) |

## Rest and Rest+

The same firmware; it reads which board it is on when it starts.

| | Rest+ | Rest |
|---|---|---|
| Battery and charging base | yes ([power controller](docs/rest-plus-power.md)) | none |
| Battery level and power source on its page | yes | none |
| Start over (wipe its settings) | hold power and the two-arrows button about 6 s | hold the two-arrows button 10 s |
| [Travel mode](docs/your-hatch.md#travel-mode) | hold the two-arrows button 3 to 6 s and let go | none |
| Status lights underneath | Wi-Fi, battery, lock | Wi-Fi, lock |

[`esphome/hatch-rest.yaml`](docs/original-rest-firmware.md), the original project's Home Assistant firmware for the
Rest, is here too. **Never put that one on a Rest+.**

## Reference

| | |
|---|---|
| The firmware | [the Hatch's own page](docs/web-page.md), [config guide](docs/rest-plus-2-esphome.md), [what differs from stock](docs/fork-changes.md) |
| Hardware | [in brief](docs/hardware-in-brief.md), [full map](docs/hardware-map.md), [teardown](docs/teardown.md), [clock display](docs/display-protocol.md), [Rest+ power](docs/rest-plus-power.md), [Rest+ indicators](docs/rest-plus-indicators.md) |
| Stock firmware | [architecture](docs/firmware-architecture.md), [how it was analysed](docs/methodology.md), [open questions](docs/open-questions.md), [fetching an image](fetcher/README.md) |
| By hand | [probe firmware](docs/probe-firmware.md), [serial flashing](docs/serial-flashing.md), [host tests](tests/README.md), [analysis helpers](tools/README.md), [contributing](CONTRIBUTING.md) |

## Hatch Baby Changelog

Summary of additions and changes made on the `hatch-baby` branch to support the **Hatch Baby** (`Rest Baby`, firmware `11.1.650`):

- **BLE Flasher & Wi-Fi Setup**:
  - Updated [`flasher/stock_protocol.py`](flasher/stock_protocol.py), [`flasher/server.py`](flasher/server.py), and [`flasher/dashboard.html`](flasher/dashboard.html) to recognize `Rest Baby*` Bluetooth advertisements, handle BLE inspection/connection reliably, and allow manual Wi-Fi SSID/password entry when the host computer is on Ethernet or a different network.
- **Hatch Baby Hardware Component & Configs**:
  - Added [`esphome/components/hatch_baby/`](esphome/components/hatch_baby/), [`esphome/hatch-baby.yaml`](esphome/hatch-baby.yaml), and [`esphome/hatch-baby-release.yaml`](esphome/hatch-baby-release.yaml) for the `0x55` display/touch/GPIO co-processor, `0x2A` NTP8918 class-D amplifier (with temporary `BCLK` boot clock and 172-write DSP init table), and Hatch Baby pinout.
- **Physical Controls**:
  - Mapped the rotary volume knob (`0x55` `reg 0x24`) to `volume_up`/`volume_down`, top knob press (`0x55` `reg 0x23`) to `touch` (play/cycle favorites, hold to turn off), `GPIO33`/`GPIO27` to `brightness_up`/`brightness_down`, and `GPIO34`/`GPIO36` to `night_light`/`bottom`.
- **Tap-for-Time (Accelerometer Knock)**:
  - Added I2C accelerometer probing/initialization (`MSA301`, `DA260`, `MSA311`, `MSA321`, `DA213`/`DA217`) configured for active motion `INT1` on `0x55` `REG_MCU_GPIO_IN` bit 1, plus `on_knock` -> 5-second `peek_clock` overlay.
- **7-Segment Display**:
  - Added `hatch_baby` character-mode output in [`hatch_display`](esphome/components/hatch_display/), `show_time_overlay()` with colon support, and automatic lowercase `a–z` → uppercase `A–Z` conversion so both custom Display Text and system messages (`LOCK`, `SNOO`, etc.) render cleanly instead of squares.
- **Webapp Sound Library & Favicon**:
  - Fixed [`library.js`](esphome/components/hatch_web/page/library.js) so empty `localStorage` caches don't hide SD-card files and nonexistent Rest+ `/Sleep_Sounds` entries are filtered out, exposing all ~117 Hatch Baby SD-card sounds with clean titles (`sounds.js`).
  - Embedded a custom `32x32` inline PNG favicon in [`page.html`](esphome/components/hatch_web/page/page.html).
- **Additional Light Effects**:
  - Added 8 dynamic light effects (`Skin to Skin`, `Silent Drift`, `Coastal Mist`, `Infant Massage`, `Morning Dew`, `Morning Glory`, `Amethyst`, and `Cherry Blossom`) in [`hatch_night_light`](esphome/components/hatch_night_light/), [`hatch_plus`](esphome/components/hatch_plus/), and [`hatch_web`](esphome/components/hatch_web/) (using spare bit `0x40` in `Favorite::flags`), selectable in both Home Assistant and the webapp.

## Credits

A fork that stands on upstream work by:

- **[redi2001/hatch-rest-esphome](https://github.com/redi2001/hatch-rest-esphome)** (head repository): created the unified ESPHome firmware, on-device favorites/schedules, built-in web app, signed self-update, and Rest/Rest+ (2nd gen) support that this Hatch Baby fork is built upon.
- **[w1ll1am23/hatch-riot-re](https://github.com/w1ll1am23/hatch-riot-re)**: reverse engineered the stock firmware
  and the hardware, and wrote the ESPHome firmware for the Rest.
- **[martinemde/hatch-riot-re](https://github.com/martinemde/hatch-riot-re)**: ported it to the Rest+ and wrote the
  Bluetooth flasher that installs without opening the unit.

## Licence

[GPL-3.0](LICENSE), the licence of the ESPHome device code this firmware is built on. Copyright the authors:
w1ll1am23, martinemde and redi2001, each for their part.
