# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this is

A standalone NOAA tide chart for the Waveshare ESP32-S3-Touch-LCD-7. The tide logic and the chart
are ported from the MagicMirror² module [MMM-TideChartSVG](https://github.com/zchadick/MMM-TideChartSVG),
and its behavior should match that module unless a difference is listed below. One feature is this
project's own: the optional **oyster warning** in the header, from Washington State's shellfish data
(see "Oyster warning" below). The board code
(display, touch, Wi-Fi, night hours, daily reboot) comes from the sister project
[esp32_ferry](https://github.com/zchadick/esp32_ferry), which brought up the same board.

**Hardware:** ESP32-S3 (16 MB flash, 8 MB OPI PSRAM). 800×480 RGB parallel panel (ST7262) with a
GT911 touch controller on I2C (address 0x5D, shared with the CH422G). The CH422G IO expander drives
touch reset (EXIO1), the backlight (EXIO2, on/off only), LCD reset (EXIO3) and SD chip select (EXIO4).
The touch version is required for double tap to fetch.

**Scope.** Keep it extremely simple:
- One station (and, for the oyster warning, one beach). Settings are compile-time only
  (`include/config.local.h`); reflashing to change them is fine.
- The only touch feature is double tap to fetch (with a cooldown), which also wakes the screen
  during its nightly off hours.
- No setup portal, web server, OTA updates, GPIO LEDs or buttons, or multi-station support.

### Privacy and background processes

The board runs only what the tide chart needs, and sends as little off the device as it can.
- **No other processes.** The only tasks are the UI loop and the network task, plus what Wi-Fi and
  the system themselves need. Don't add background services, and don't start anything the build
  happens to link in but doesn't use (Bluetooth, ESP-NOW, mDNS, a web server, OTA updates).
- **No third-party analytics, telemetry or cloud services**, and no crash or usage reporting.
- **Only this traffic leaves the device:**
  - Wi-Fi scan, join and DHCP with the router. The network name comes from the optional
    `CONFIG_HOSTNAME` in `config.local.h`; keep the name itself out of tracked files.
  - DNS lookups through the router.
  - SNTP time sync (`pool.ntp.org`, `time.google.com`, `time.nist.gov`).
  - HTTPS to NOAA's Tides & Currents API (`api.tidesandcurrents.noaa.gov`).
  - HTTPS to the ETSS surge forecast's data files (`slosh.nws.noaa.gov`: a GET for the station list,
    a POST with the station ID), only when `CONFIG_ETSS_THRESHOLD` is set.
  - HTTPS to the Washington State Department of Health's shellfish data (ArcGIS feature services on
    `services8.arcgis.com`), only when the shellfish warning is configured: GETs for the configured
    biotoxin closure zones and beach by ID, and the list of temporary polluted areas (fetched whole
    and checked on the device), every 6 hours and on double tap; the list of Vibrio advisory areas
    (also fetched whole and checked on the device) only once after each start. No location or other
    data is sent.

  Anything new that would send data off the device needs the user's approval first.
- The serial log goes only to the USB cable. Nothing is logged to flash or sent over the network.

## Layout

| Path | What |
|---|---|
| `lib/tide_core/` | Tide logic and chart layout, plain C++17 with no hardware code. Unit-tested on the host. |
| `lib/sim_support/` | Recording names for NOAA, ETSS and DOH responses (simulator replay and the tests' stand-in NOAA). |
| `src/ui/` | The LVGL screen, shared by the board and the simulator. `src/ui/fonts/` is generated (see below). |
| `src/sim/` | Desktop simulator: headless LVGL display → PNG, curl or replayed HTTP, `main`. |
| `src/board/` | Board firmware: `display` (CH422G, RGB panel, LVGL driver), `network` (Wi-Fi, SNTP, HTTPS), `touch` (GT911), `main` (UI loop and network task). |
| `include/` | `config.example.h` (committed), `config.local.h` (git-ignored), `app_settings.h`, `lv_conf.h`, `noaa_root_ca.h`, `etss_root_ca.h`. |
| `test/` | Unity tests (`test_*/test_main.cpp`), `fake_noaa.h`, and `fixtures/`: real NOAA responses copied from MMM-TideChartSVG's tests, and real DOH responses for Seattle (`doh-*.json`, Dec 10, 2026: zone 91.01 Alki, beach 292 Lincoln Park, all polluted and Vibrio areas). |
| `tools/readme/` | The README's screen image: `config.h` (Seattle, every feature on) and `make_screen.sh` (builds `env:readme`, replays the fixtures, writes `docs/screen.png`). |
| `tools/fonts/` | `build.mjs` turns Roboto Condensed and two Font Awesome arrows into LVGL fonts (`npm install && npm run build`). |

### tide_core modules

- `tide_time`: time zones from POSIX TZ rules (the board has no IANA database), the chart window
  (`chartWindow`), `nextDailyRefresh` (00:01), `nextTimeOfDay` (reboot, screen hours), formats.
- `noaa`: request URLs and parsers (ArduinoJson with filters). `json_memory` lets the board give
  ArduinoJson a PSRAM allocator.
- `subordinate`: `correctPoints` and `modelCurve` (blend by time), as MMM-TideChartSVG.
- `etss`: the ETSS surge forecast's parsers (station list CSV, station data JSON), `nearestEtssStation`
  and `adjustCurve`, as MMM-TideChartSVG `lib/etss.js`.
- `shellfish`: the oyster warning (this project's own; see "Oyster warning"): DOH request URLs, the
  parsers (`parseDohZones`, `parseDohBeach`, `parseDohPolygons`), `locate` (inside / within 100 m /
  outside a set of polygons), the oyster rules (`oysterBiotoxin`, `oysterClassification`,
  `assessOysters` → `OysterStatus`), and the header's text (`oysterMessage` → colored `TextPart`s,
  with the 24-hour expiry and the Vibrio season applied at display time).
- `tide_service`: the fetch cycles as one polled loop: the startup step (name and offsets), daily
  predictions (00:01, hourly retry), observations (every `CONFIG_OBSERVATION_INTERVAL_MS`), the
  ETSS surge forecast (every 6 h, when a threshold is set; `etssVisible` is decided when ETSS data or
  new predictions arrive), the DOH data for the oyster warning (every 6 h, when its settings are set;
  the Vibrio areas only until they work once per restart; `state().oysters`), and `requestRefresh` for the double tap (all of them).
- `chart_model`: the port of `lib/chartSvg.js`. Instead of SVG it returns every element's position
  (`Chart`), plus `shownExtremes`, `etssShown`, `overlayState`, `observationNote`. The `Geometry`
  defaults are the module's 400 × 400, which the tests use; `src/ui` passes the screen's.
- `chart_raster`: draws the chart's graphics (shading, grid, curves, points, now-line and dot) into
  an RGB565 buffer, anti-aliased, with the module's CSS colors. `changedColumns` gives the strip to
  redraw when "now" moves.
- `screen_schedule`, `manual_refresh`, `wifi_problem`: from esp32_ferry (local time instead of
  Seattle time).
- `platform.h`: the injected `HttpGet`, `HttpPost` (ETSS only), `Clock` and `Logger`. DOH uses GET.

### The screen (`src/ui/ui.cpp`)

- Header: the station name (MagicMirror's module header: uppercase, grey, rule under it; `*` for a
  modeled curve; blue while a fetch runs), the date and time at the right (the colon blinks each
  second: a background-colored box covers it in odd seconds, `clockColonShown`).
- The oyster warning (when set): one LVGL label with recolor (`#rrggbb text#`), 16 px (`font_small`,
  the date's size), on the date's baseline, centered between the end of the name and the date with at
  least 16 px each side (`layoutHeader`). A name too long for both is cut with "…" (the name label
  has a one-line height, which `LV_LABEL_LONG_DOT` needs). The text is recomputed each minute
  (`refreshOyster`) and on new data; the header is laid out again only when the name, the text or
  the date changes.
- The chart: an `lv_canvas` (800 × 404, buffer in PSRAM) drawn by `chart_raster`, with LVGL labels
  on top for all text. The rotated axis title is drawn into a scratch canvas and rotated by hand
  (LVGL 8 didn't draw a transformed label here).
- New data redraws the whole chart. Each minute, only the columns around the old and new "now" are
  redrawn (`changedColumns`), and labels turn grey as their times pass.
- Status line at the bottom: "(latest update failed)" and the old-observations note.

## Commands

PlatformIO runs from the project-local virtual environment, and packages download into `.pio-core/`
(set by `core_dir` in `platformio.ini`), so nothing is installed system-wide.

```bash
.venv/bin/pio test -e native                    # all unit tests
.venv/bin/pio run -e sim                        # build the simulator
.pio/build/sim/program --once                   # live: one fetch → sim_out/latest.png
.pio/build/sim/program --replay test/fixtures --station 9445958 --at "2026-11-09 23:00"   # replay
.pio/build/sim/program --replay test/fixtures --station 9445882 --at "2026-11-22 12:00"   # subordinate
.pio/build/sim/program --record sim/recordings/<name>   # live, saving responses for replay
tools/readme/make_screen.sh                     # the README's screen image → docs/screen.png
.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>   # build and flash the board
.venv/bin/pio device monitor -e esp32s3 --port <port>          # the board's log
```

Replay serves saved responses whatever dates are asked for, so pick an `--at` inside the recording's
window (the fixtures: Bremerton Nov 9–10, 2026; Eagle Harbor Nov 22–23, 2026). To try optional
settings in the simulator, build with e.g.
`PLATFORMIO_BUILD_FLAGS="-D CONFIG_MEAN_SEA_LEVEL=6.78 -D CONFIG_EXTREME_LOW=-1.5 -D CONFIG_EXTREME_HIGH=11.6"`.
The fixtures include ETSS data for Seattle (Nov 21–26, 2026): with
`-D CONFIG_ETSS_THRESHOLD=0.5`, the Eagle Harbor replay shows the dashed forecast line. The build
flags override `config.local.h` only for settings it leaves out. The fixtures' DOH data is for
Seattle (zone `"91.01"`, beach `292`): with `-D CONFIG_SHELLFISH_ZONES=\"91.01\" -D
CONFIG_SHELLFISH_BEACH=292` the header shows "Oysters Closed (pollution)"; with other IDs a replay
shows the yellow or gray text (zones and beaches the recording doesn't have). To see the other
states, copy the fixtures and edit `doh-zones.json` (`SPECIEDESCRIPTION`) or `doh-beach-292.json`
(`CLASSIFICATION`); the dates don't matter for DOH data, except the Vibrio note (May–September).

Simulator frames go to `sim_out/` (git-ignored): `latest.png`, `frames/<local time>.png`, and
`index.html`, a viewer that reloads the latest frame. The chat panel can't show embedded local
images, so link the file for the user instead.

## Building and flashing the board

This section is written so that anyone with the board can fork the repo and build, flash and update
the firmware on their own computer, alone or with an AI assistant. Follow the steps in order. Every
command runs from the repository root. The board and the tools are the same as esp32_ferry's, so
these steps match its CLAUDE.md. Only the settings differ.

The procedure was developed and checked on **macOS** (Intel). The Linux and Windows notes follow the
tools' documentation but haven't been tried on this project yet.

### The minimum, to build and flash

If you only want to put the firmware on a board (for example, to change the station or the Wi-Fi),
this is all you need, on the computer the board is plugged into:

1. **Python 3.10+** and **PlatformIO Core**. If `pio --version` already works on your computer, you
   can use that `pio` in place of `.venv/bin/pio` below (6.2.0 is what was tested). Otherwise:
   `python3 -m venv .venv && .venv/bin/pip install platformio==6.2.0`.
2. **The repo**, cloned with git or downloaded as a ZIP.
3. **`include/config.local.h`**, copied from `include/config.example.h` with your Wi-Fi, station and
   time zone (step 4 of [One-time setup](#one-time-setup-on-a-new-computer)).
4. **The board connected** (switch in UART1, data cable in the UART port; see
   [First-time hardware setup](#first-time-hardware-setup-switch-and-cable)), then
   `.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>`.

The first build downloads the board's platform, compiler and libraries (1–2 GB, several GB once
unpacked) into `.pio-core/` and `.pio/` in the repo, even if PlatformIO, Arduino or ESP-IDF is
already installed elsewhere. That keeps builds the same on every computer. The first build can take
half an hour on a slow computer; later builds only rebuild what changed. You don't need these to
flash: git, esptool, a C/C++ compiler for the computer (only for the unit tests and the simulator),
or Node.js (only for regenerating fonts).

The board doesn't store settings separately. The firmware is one program, built from this code, the
libraries and your `config.local.h`. So any settings change needs a new build and flash. The tools
in `.venv/` and `.pio-core/` stay on the computer between updates.

### What gets downloaded, from where, and which version

None of this is committed to the repo. It all downloads into folders that git ignores (`.venv/`,
`.pio-core/`, `.pio/`). Versions are pinned so a fork builds the same firmware that was tested here
(checked Dec 28, 2026; see "Keep the firmware's software up to date" under Conventions).

| What | Version | Where it comes from | Where it ends up |
|---|---|---|---|
| Python | 3.10 or newer (developed with 3.14) | [python.org](https://www.python.org/downloads/) or your OS | system-wide (you install it) |
| C/C++ compiler for your computer (only for unit tests and the simulator) | any recent clang or gcc | macOS: Xcode Command Line Tools (`xcode-select --install`); Linux: `build-essential` or `gcc-c++`; Windows: MinGW-w64 (e.g. via MSYS2) | system-wide (you install it) |
| PlatformIO Core (`pio`) | 6.2.0 | PyPI [`platformio`](https://pypi.org/project/platformio/) | `.venv/` |
| esptool (only for checks by hand) | 5.7.0 | PyPI [`esptool`](https://pypi.org/project/esptool/) | `.venv/` |
| ESP32 platform (pioarduino) | 61.04.00 | <https://github.com/pioarduino/platform-espressif32/releases/download/61.04.00/platform-espressif32.zip> (set in `platformio.ini`) | `.pio-core/platforms/espressif32/` |
| Arduino-ESP32 core (Arduino on ESP-IDF 6) | 4.0.0 | chosen by the platform | `.pio-core/packages/framework-arduinoespressif32/` |
| Arduino-ESP32 precompiled ESP-IDF libraries | 6.1.1 (sha 051e4c4eb20) | chosen by the platform | `.pio-core/packages/framework-arduinoespressif32-libs/` |
| Compiler (GCC for Xtensa) | 15.2.0 (2025-12-04 build) | chosen by the platform | `.pio-core/packages/toolchain-xtensa-esp-elf/` |
| esptool used by the upload | 5.6.0 | chosen by the platform | `.pio-core/packages/tool-esptoolpy/` |
| LVGL (the screen's graphics library) | 8.4.0 (`~8.4.0`; 9 held back, see Open work) | [PlatformIO registry](https://registry.platformio.org/libraries/lvgl/lvgl) | `.pio/libdeps/<env>/lvgl/` |
| ArduinoJson | 7.4.3 (`^7.4.2`) | [PlatformIO registry](https://registry.platformio.org/libraries/bblanchon/ArduinoJson) | `.pio/libdeps/<env>/ArduinoJson/` |
| Unity (unit tests only) | 2.6.1 | PlatformIO registry | `.pio/libdeps/native/Unity/` |

Why pioarduino rather than Espressif's own PlatformIO platform: `platformio/espressif32` still ships
Arduino-ESP32 2.x. pioarduino packages the current releases, so `platformio.ini` points at a specific
release zip. Don't use its `stable` URL: it moves, so builds stop being repeatable. There's no
Waveshare download. The display uses ESP-IDF's `esp_lcd` RGB panel driver (part of the core), with
the pins and timings from Waveshare's board definition, as in esp32_ferry.

### One-time setup on a new computer

1. **Install Python 3.10+ and git.** Check with `python3 --version` and `git --version`. The unit
   tests and the simulator also need a C/C++ compiler (see the table); the firmware build doesn't.
2. **Fork and clone** the repo, then `cd` into it. On **Windows**, clone to a short path such as
   `C:\esp32_tide`: the toolchain unpacks inside the repo, and deep paths can hit Windows' path
   length limit.
3. **Create the project's Python environment** (nothing is installed system-wide):
   ```bash
   python3 -m venv .venv
   .venv/bin/pip install platformio==6.2.0
   .venv/bin/pip install --only-binary=cryptography esptool==5.7.0   # optional: only for flash-id checks
   ```
   `--only-binary=cryptography` makes pip use a prebuilt wheel instead of building it from source
   (which needs Rust and OpenSSL and usually fails). On **Windows** the paths are `.venv\Scripts\pio`
   and `.venv\Scripts\esptool`.
4. **Create your settings file** (it holds your Wi-Fi password, and git ignores it):
   ```bash
   cp include/config.example.h include/config.local.h
   ```
   Then edit `include/config.local.h`. Every setting is explained in the file and in README.md
   ("Settings"). The ones you must set:
   - `CONFIG_WIFI_NETWORKS`: your 2.4 GHz networks (the ESP32-S3 has no 5 GHz) as
     `{"name", "password"}` pairs. Use `""` for an open network, and keep the backslash at the end of
     each line.
   - `CONFIG_STATION_ID`: the NOAA station, from its page on <https://tidesandcurrents.noaa.gov>
     (e.g. `"9447130"` for Seattle). Subordinate stations (IDs that don't start with a digit, or
     stations without their own water-level data) work too.
   - `CONFIG_TIMEZONE`: a POSIX TZ rule such as `"PST8PDT,M3.2.0,M11.1.0"`, not a name like
     `America/Los_Angeles`. The file lists the US zones.

   Everything else can stay at its default to start with. The optional features (the MSL line,
   extreme tide badges, the storm surge forecast and the oyster warning) are off until you set
   them. A missing or half-set setting stops the build with a message naming it
   (`include/app_settings.h`).

   **Never commit this file or paste its values anywhere.** A built firmware image contains them
   too, so don't share `.bin` files.
5. **Download the board's platform and compiler** (this also happens on the first build):
   ```bash
   .venv/bin/pio pkg install -e esp32s3
   ```
6. **Check that everything works without the board:**
   ```bash
   .venv/bin/pio test -e native        # unit tests; all should pass (needs the host compiler)
   .venv/bin/pio run -e esp32s3        # builds the firmware; ends with [SUCCESS]
   ```

### First-time hardware setup (switch and cable)

Do this once, before the first flash. Getting the switch and cable right was the hardest part of
bringing this board up (in esp32_ferry), so follow it exactly.

**What you need:**
- The Waveshare ESP32-S3-Touch-LCD-7, **touch version** (needed for double tap to fetch).
- **A USB-C cable that carries data.** Many USB-C cables only carry power and look the same. With a
  charge-only cable the board powers up, but the computer never sees a serial port.
- A free USB port. The board takes all its power from this cable.

**The two USB-C ports**, labeled on the board:
- **UART**: goes through a WCH CH343 USB-serial chip. **Use this one** for flashing, the log and
  power.
- **USB**: the ESP32-S3's own USB. **Don't use it.** It shares pins with the CAN bus and didn't show
  up on the computer at all during bring-up.

**The UART1/UART2 switch**: the small slide switch on the back labeled **UART1 / UART2** ("UART
selection" on Waveshare's board diagram).
- It must be in **UART1** for the UART USB-C port to work.
- In **UART2** the computer still shows a serial port, but the chip never answers: the upload fails
  with "No serial data received" and the log stays silent. Boards have come from the factory set to
  UART2.
- **Leave every other switch and jumper as shipped.**

**Steps:**
1. Unplug the board before touching the switch.
2. Slide the **UART1 / UART2** switch to **UART1** (a fingernail or toothpick helps).
3. Plug the data cable into the port labeled **UART**, then into the computer.
4. The screen lights up: Waveshare's factory demo on a new board, this firmware on a flashed one.
5. Check for the serial port (next section). If none appears, try another cable first.

### Connecting the board

1. **Switch in UART1, cable in the UART port.**
2. **Find the serial port** (the CH343, USB ID 1a86:55d3):
   - **macOS:** built-in driver; `/dev/cu.usbmodem<serial number>`. List with `ls /dev/cu.usb*`. The
     name can change between plug-ins or USB ports, so list again if the upload can't find it.
   - **Linux:** `cdc_acm`; usually `/dev/ttyACM0`. You may need to join the `dialout` (or `uucp`)
     group and log in again.
   - **Windows:** a COM port under "Ports (COM & LPT)" in Device Manager. If none appears, install
     WCH's CH343 driver from <https://www.wch-ic.com/downloads/CH343SER_EXE.html>.
3. **Check the connection** (optional):
   ```bash
   .venv/bin/esptool --port <port> flash-id
   ```
   It should report an ESP32-S3, 16 MB flash and 8 MB embedded PSRAM. If it says "No serial data
   received", put the board into download mode by hand: hold **BOOT**, press and release **RESET**,
   release **BOOT** (the screen goes dark), and run it again with `--before no-reset`.

### Flashing (installing) the firmware

```bash
.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>
```

This builds if needed, writes the board and resets it, and should end with "Hash of data verified"
and `[SUCCESS]`. No buttons are needed. If it can't connect, use the BOOT/RESET sequence above. If
the screen stays blank afterwards, press **RESET**. The first flash replaces Waveshare's factory
demo. To get the demo back, use the firmware on Waveshare's wiki page for the board (or a backup made
with esptool before the first flash).

**Watching the log** (115200 baud; opening the port resets the board, which is fine):

```bash
.venv/bin/pio device monitor -e esp32s3 --port <port>     # Ctrl+C to quit
```

**What a good first start looks like:**
- Log: `=== Tide chart ===` with the PSRAM size (about 8 MB), `Display ready`, then joining Wi-Fi,
  the clock being set, the station and its fetches, and `chart drawn in … ms`. After that, a
  `memory: heap … free (min …), PSRAM … free; screen … frames/s` line once a minute.
- Screen: the station name (blue while a fetch runs), the date and time at the right, then the
  chart. The first fetch takes up to about 30 s with every feature on.
- **Wi-Fi trouble is shown on the screen**, in plain words: no saved network in range, a wrong
  password, or a network that refused the board, with the board's MAC address for networks that let
  in only known devices. It keeps trying by itself.
- **A setting the board can't use** (e.g. a time zone rule it can't read) shows "Settings problem:
  …" on the screen and in the log, and nothing is fetched. Fix `config.local.h` and flash again.

Include the log when asking for help, but take out anything private first (network names).

### Updating the board later

After changing the code or `include/config.local.h`:

1. `git pull` (or merge from upstream) if you're picking up new code.
2. `.venv/bin/pio test -e native`: all tests should pass. You can skip this if you changed only
   `config.local.h` (the tests don't use it).
3. Connect the board (UART port, switch in UART1).
4. `.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>`.
5. Watch the log or the screen to check that it started.

Delete `.venv/` and `.pio-core/` to start fresh; the next build downloads everything again.

### Other targets (not needed for the board)

- **Simulator** (`-e sim`, `-e readme`): macOS only as set up (it links the macOS SDK's curl and
  zlib). Useful to try settings before flashing; see Commands.
- **Fonts** (`tools/fonts`): only to change the fonts. Needs Node.js: `npm install && npm run build`
  there. The generated fonts are committed, so a normal build doesn't need Node.

## Conventions

- **Keep README.md up to date.** Any change to behavior, settings or defaults, setup, build or flash
  steps, display rules, or limitations updates README.md in the same commit.
- **Keep the README's screen image up to date.** Any change that alters what the screen looks like
  (layout, colors, fonts, labels, a new or changed chart feature) reruns `tools/readme/make_screen.sh`
  and commits the new `docs/screen.png` with it. The image should show every chart feature: when one
  is added, turn it on in `tools/readme/config.h`, or make up data for it if the fixtures can't show
  it (and say so in the README's caption). Look at the image before committing.
- **Keep the Mac awake during hardware testing (macOS only).** When testing on the board (flashing,
  watching the serial log, or a test build the user watches on the screen), start `caffeinate -dis`
  in the background first, and stop it as soon as that testing is finished.
- **Spelling:** American English in docs, comments and UI text.
- **Times** are UTC milliseconds (`int64_t`) everywhere. Convert to local time only for display.
- **Tests** are written alongside each behavior change. When porting from MMM-TideChartSVG, port its
  JS test cases case by case (the chart tests use the module's 400 × 400 geometry for that reason).
- **No exceptions** in `tide_core`. Parsers return `bool` with an error string.
- **Fonts** are generated: change `tools/fonts/build.mjs`, never the `.c` files. Pass only relative
  paths to `lv_font_conv` (it copies its command line into each file).
- **Screen layout** constants live at the top of `src/ui/ui.cpp`. After a layout change, check the
  replays above (Bremerton with and without MSL and extremes, and Eagle Harbor).
- **Keep the firmware's software up to date with every flash.** Before each flash, check for newer
  releases of the toolchain and libraries (the pioarduino platform and Arduino core / ESP-IDF, LVGL,
  ArduinoJson, and the PlatformIO packages in `.pio-core/`), and update to them, so the board never
  runs legacy software with known security holes. Security fixes (mbedTLS, Wi-Fi, lwIP) matter most,
  since the board makes HTTPS requests. If an update breaks something or needs a larger change (e.g.
  LVGL 8 → 9), say so and ask before taking it; note anything held back, and why, in "Open work".
  Also check the TLS root certificates' expiry dates.
- **Read the code, not only the docs.** Some behavior is documented only in comments in the code.
  When debugging or explaining what the board does, especially anything on the display, read the
  whole repository, comments included, rather than relying on README.md and this file alone.

## Things that differ from MMM-TideChartSVG

- **Time zone** is a POSIX TZ rule (`CONFIG_TIMEZONE`, e.g. `"PST8PDT,M3.2.0,M11.1.0"`), not an IANA
  name, and is required (the board has no zone of its own).
- **Settings** are compile-time `#define`s in `config.local.h`. `stationName` is
  `CONFIG_STATION_NAME`; `width`, `height` and `overlayUpdateInterval` aren't settings (the chart
  fills the screen, and the overlay moves once a minute).
- **ETSS** settings are `CONFIG_ETSS_THRESHOLD` and `CONFIG_ETSS_STATION`. ETSS is fetched every
  6 hours, not the module's 3 (the user's choice, Dec 2026: ETSS runs 4 times a day, and the oyster
  warning shares the cycle).
- **Header** also shows the date and time at the right (the board has no other clock).
- **Loading:** the station name turns blue (the chart curve's #7fa7c9) while a fetch runs (at least
  2 s), in place of the module's "Loading tides…" status after the first data. It was yellow until
  Dec 2026; the user moved it to blue because the oyster warning uses yellow for "Check DOH".
- **Double tap** fetches predictions, observations, the ETSS forecast and the oyster warning's DOH
  data right away, with a 30 s cooldown (as esp32_ferry).
- **Oyster warning:** not in the module at all (see "Oyster warning").
- **Requests** run one after another, not in parallel.
- **Night hours, daily reboot, Wi-Fi messages and the MAC address notice** come from esp32_ferry.
- **The now label** steps up or down out of the way of the highs' and lows' labels (`clearTop`); the
  module lets them overlap.
- **Sizes:** the chart is 800 × 404 with labels at 20 px and lines 1.5× the module's widths.

## Oyster warning

This project's own feature (not in MMM-TideChartSVG), designed with the user in Dec 2026. Code:
`lib/tide_core/src/shellfish.*` (rules and parsers), `tide_service` (the fetch), `src/ui/ui.cpp`
(`refreshOyster`, `layoutHeader`), tests in `test/test_shellfish/`. Settings:
`CONFIG_SHELLFISH_ZONES` (DOH biotoxin ZONEIDs, comma-separated strings of digits and dots) and
`CONFIG_SHELLFISH_BEACH` (a DOH BEACHID), both or neither (`app_settings.h` stops the build
otherwise). Without them nothing is fetched and nothing is shown.

### What it shows (the user's decisions)

Text between the station name and the date, 16 px, for **oyster harvest only** (the user narrowed it
from "shellfish" so every case can be decided):

| Text | Color | When |
|---|---|---|
| `Oysters Closed (biotoxin)`, `(pollution)`, `(biotoxin, pollution)` | red `#ff6b6b` | Only when DOH's data is unambiguous: a zone closed for "All Species" or "All Species excluding …" (unless the exclusion names oysters), a species list naming oysters, a beach classified "Closed", or a beach inside a polluted area. **Red wins**: nothing unclear is mentioned next to it. |
| `Oysters: Check DOH (biotoxin)`, `(pollution)`, `(biotoxin, pollution)` | yellow `#ffcc00` | The board has data but it isn't a clear closed or clear no-warning: "Conditionally Open" (the user's example) or "Unclassified" beaches, any species text or classification not listed here, a configured zone or the beach missing from DOH's answer, a beach without a position, or a beach within 100 m of (but not inside) a polluted area. The reason is always shown. |
| `No Oyster Warnings` | green `#7bd88f` | Every zone clear for oysters ("None", or a list of only butter clams, varnish clams, geoducks, razor clams, scallops), the beach "Open", not near a polluted area. |
| `No Oyster Warnings · Vibrio season` | green, gray ` · `, yellow | The same, May 1 – Sep 30 local time, at a beach in or within 100 m of a Vibrio advisory area (the user picked this from mockups over leaving Vibrio out or turning the whole line yellow). |
| `Oyster Status Unknown` | gray `#999999` | No information: never fetched, or the last successful fetch is over 24 hours old. A failed fetch keeps the last result until then (the user's choice), so one failure never hides a closure. |

The rule of thumb, in the user's words: no information → gray; information the board doesn't
understand, or that isn't a clear closed or no-warning → yellow. When in doubt, yellow, never green.
Out of scope by decision: WDFW harvest seasons (not health), other species, other states.

### The data (DOH's ArcGIS feature services)

The Department of Health publishes the data behind its Shellfish Safety Map as public ArcGIS
feature services: `https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/<layer>/FeatureServer/0/query`,
no key, JSON. Each fetch (`fetchShellfish`) is three GETs, all or nothing (one failure keeps the last
result), plus the Vibrio areas while they haven't worked yet this restart:

| Request | Layer | Size | Used for |
|---|---|---|---|
| `where=ZONEID IN ('91.01',…)` | `Biotoxin_Closure_Zones` | < 1 KB | `SPECIEDESCRIPTION` per zone. DOH edits it when closures change (hourly at most). |
| `where=BEACHID=292` | `Recreational_Shellfish_Beaches` | < 1 KB | `CLASSIFICATION` (pollution) and `Midx`/`Midy` (WGS 84 lon/lat of the beach's midpoint) |
| `where=1=1`, full detail | `Shellfish_Polluted_Areas_view` | ~19 KB, ~12 areas | temporary pollution closures (sewage spills, …), checked on the board |
| `where=1=1`, `maxAllowableOffset=0.0002`, 4 decimals | `Vibrio_High_Risk_Area_for_SSmap` | ~127 KB, 28 areas | the Vibrio note, checked on the board. **Once per restart** (see below). |

**The Vibrio areas are fetched once per restart** (the user's design, Dec 2026). They are the one big
download (~127 KB, then a parse into polygons), they rarely change (last edited 2025), and the board
restarts every day. So `fetchShellfish` fetches them only while `vibrioKnown_` is false, works out
`inVibrioArea` for the beach, and keeps only that yes/no (`vibrioArea_`); the response and polygons
are freed at once (their own scope). Later 6-hour fetches and the double tap don't ask for them. A
failed Vibrio download doesn't fail the rest: the warning still shows, the Vibrio note stays off, the
log says "DOH Vibrio areas unavailable, retrying with the next DOH fetch", and the next fetch tries
again. Without the beach's position (DOH didn't return it) they aren't fetched yet either. The log
line `DOH Vibrio areas: the beach is in one (kept until the next restart)` marks the one success.

Why it's built this way (all checked against live data, Dec 2026):
- **No location leaves the board.** ArcGIS could answer "which zone contains this point", but that
  sends coordinates to Esri. Zones and the beach are asked for by ID; the area layers come whole.
- **Biotoxins come from the zones, not the beach layer.** The beach layer has biotoxin and WDFW
  season fields of its own, but every record carried the same "updated" date weeks old, and 44 beaches
  disagreed with the zone they sit in; DOH's own daily PDF bulletin
  (`fortress.wa.gov/doh/eh/portal/odw/si/BiotoxinBulletin.aspx`) agreed with the zones. Only the
  beach's classification (which rarely changes) and position are used.
- **The 100 m tolerance:** beaches are points on the shoreline and the Vibrio polygons trace the
  shoreline, so of the ~92 beaches next to a Vibrio area, about half sit just outside it (most within
  50 m). "Inside or within 100 m" gives the same answer at full and simplified detail for all 502 DOH
  beaches, which is why the Vibrio layer can be simplified (266 KB → 127 KB). Polluted areas are
  small, so they stay at full detail and "inside" (red) vs "near" (yellow) stays exact.
- **ArcGIS errors come back as HTTP 200** with `{"error": {...}}`; the parsers treat them, non-JSON
  and `exceededTransferLimit` (more than one page) as a failed fetch. An empty `features` array is
  an answer (the ID wasn't found: logged, and yellow).
- **ZONEID is a string** (`"91.01"`), BEACHID a number. The settings allow only digits and dots in
  zone IDs, so they can go into the query unescaped (quotes are `%27`).
- Dead ends: DOH's old ArcGIS server (`fortress.wa.gov/doh/arcgis`, used by the old county beach
  list) returns 404; DOH's yearly Vibrio risk categories for commercial growing areas aren't
  published per area in a readable form; WDFW has no feed for seasons or emergency closures.
- Other layers in the same service, not used: `Shellfish_Closed_Parcels` (single shoreline
  parcels), `GrowingAreasNoBiotoxin` and `Commercial_Shellfish_Growing_Areas` (commercial),
  `Shellfish_Vibrio_Advisory_Areas_view` (the same polygons as the Vibrio layer used).

### Finding the IDs for a beach

In DOH's services above: query `Recreational_Shellfish_Beaches` by `BEACHNAME` (e.g.
`where=BEACHNAME LIKE '%LINCOLN%'`) for its `BEACHID`; then the zone(s) over and next to the beach in
`Biotoxin_Closure_Zones` (`ZONEID`, `C_ZNAME`), e.g. from DOH's Shellfish Safety Map. Do that on the
Mac, not on the board. Seattle's Lincoln Park is beach `292`, zone `"91.01"` (Alki); it is classified
Closed (most city beaches are), which is what the README image shows.

### Checking it

The unit tests cover every row of the table above. For the screen, the simulator: a live frame with
`config.local.h`'s settings, the README image (Seattle, red), and edited fixture copies for the
other colors (see Commands). The log line `DOH shellfish data: biotoxin …, pollution …[, Vibrio area]`
shows the assessment on each fetch; `DOH Vibrio areas: …` appears once per restart (verified on the
board, Dec 2026).

## Gotchas

- **TLS:** NOAA's API chains to *DigiCert Global Root G2* (until 2038), in `include/noaa_root_ca.h`.
  ETSS (`slosh.nws.noaa.gov`, Let's Encrypt YR1 → ISRG Root YR, sent cross-signed by *ISRG Root X1*)
  is checked against ISRG Root X1 (until 2035) in `include/etss_root_ca.h`; if Let's Encrypt stops
  sending the cross-signed certificate, add ISRG Root YR. DOH's ArcGIS host (`services8.arcgis.com`)
  chains to the same DigiCert intermediate and root as NOAA (checked Dec 2026), so it uses
  `NOAA_ROOT_CA`; if Esri changes CA, give DOH its own root file. Each host is checked against its own root
  only. The simulator writes both to `sim_out/` for curl. macOS's curl and LibreSSL fall back to the
  system roots, so check a root with Python's `ssl` (`create_default_context(cafile=...)`) instead.
- **ArduinoJson 7** stores short decimals as `float` (1.02 comes back as 1.0199999); tests compare
  with a tolerance.
- **ArduinoJson 7 arrays are linked lists:** `array[i]` walks from the start, so loop with
  iterators. Indexing ETSS's three 2200-entry arrays tripped the board's task watchdog (fine on the
  Mac).
- **LVGL on macOS:** the `sim` target needs `lib_archive = no`.
- **Arduino's macros:** `Arduino.h` defines `word(...)` (and `min`, `max`, `abs`, …) as macros, so a
  `tide_core` name like `word` builds on the Mac and fails on the board. Build `esp32s3` before
  calling a `tide_core` change done.
- **LVGL labels cut with "…" only with a fixed height:** `LV_LABEL_LONG_DOT` with an automatic height
  wraps onto a second line instead. It also writes the dots into the label's own text, so
  `lv_label_get_text` returns the cut text: measure the text you set (`g_nameText`), never the label.
  Measuring the label left the board's name stuck at "ROCKY..." (Dec 2026): the header was laid out
  around the short station ID before the first data, the name arrived into that narrow label and was
  cut, and every later layout measured the cut text.
- **The simulator doesn't run LVGL between its steps:** it polls, shows and ticks without
  `lv_timer_handler`, so a width set by one call isn't applied before the next, and the board's order
  (the clock drawn while still loading, LVGL laying out in between) isn't reproduced. To check a
  header or label change the way the board runs it, temporarily add `ui::tick(clock());
  lv_obj_update_layout(lv_scr_act());` before the first poll in `src/sim/main.cpp`.
- **Display jitter, internal RAM budget, the 13 MHz pixel clock:** see "Display jitter" below. In
  short: the panel runs at 13 MHz, nothing may animate continuously, and keep the heap's low point
  above about 40 KB.
- **Reading the board's flash** over the CH343 at 460800–921600 baud failed with "serial noise";
  small reads at 115200 work.

## Display jitter

Read this before changing the display setup (`src/board/display.cpp`), the pixel clock, the buffers,
the fetches, or adding anything that redraws often. The board and display code come from
esp32_ferry, where the jitter was investigated on the same board with the user watching the screen
(Nov 2026; its CLAUDE.md, "Display jitter (investigated on the hardware)", has the full log). This
section is the part that applies here, plus this project's own risks.

**Symptom.** The whole screen jitters or flickers for a moment, often a single frame, while a fetch
runs. It recovers by itself at the next frame and never sticks. It doesn't show in any log: only
someone watching the screen can see it, so always ask the user.

**Cause: memory bandwidth, not power.** The 800×480 frame buffer (750 KB) is in PSRAM. The RGB
driver copies it to the panel through two bounce buffers in internal RAM, about 32 times a second at
13 MHz (39 at Waveshare's 16 MHz). During a fetch, PSRAM is also busy with Wi-Fi and lwIP buffers
(the prebuilt Arduino libraries set `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`), TLS, response bodies,
JSON parsing and LVGL drawing. When a bounce buffer can't be refilled in time, that frame glitches;
`CONFIG_LCD_RGB_RESTART_IN_VSYNC` (also set by the libraries) makes the driver recover at the next
frame. Wi-Fi power modes made no difference in esp32_ferry's tests, which ruled out power dips.

**What was tried in esp32_ferry, and the result:**

| Change | Result |
|---|---|
| An icon pulsing smoothly while loading (LVGL animation, ~30 redraws/s) | Jitter during every refresh |
| Bounce buffers 10 → 20 lines; the pulse slowed to 5 redraws/s | Still jittered |
| The pulse replaced by a static color change (2 redraws per refresh) | Still jittered: the animation wasn't the only cause |
| Pixel clock 16 MHz (three Wi-Fi power modes) / 13 MHz / 11 MHz | 16 MHz: jitter in every mode. 13 MHz: minor or none during refreshes, none otherwise. 11 MHz: no picture (the panel doesn't lock) |

Even at 13 MHz esp32_ferry still saw occasional jitter during refreshes (not every one).

**The settings this project uses** (unchanged from esp32_ferry):
- Pixel clock **13 MHz** (the log reports 31.5 frames/s). Don't go below about 12 MHz. 14 MHz wasn't
  tried and might be a middle ground.
- Bounce buffers of **20 lines** (2 × 32 KB, internal RAM), not Waveshare's 10.
- LVGL draw buffer of **20 lines** (32 KB, internal RAM), a single buffer, copied into the PSRAM frame
  buffer with `esp_lcd_panel_draw_bitmap`.
- **No continuous animations.** Loading is a color change of the station name (blue, held at least
  2 s). Small, infrequent redraws are fine: the clock's colon (a few pixels once a second), the chart's
  strip around "now" once a minute (`changedColumns`), the oyster warning's text (on new data or when
  its message changes).

**Internal RAM budget.** Bigger buffers cost internal RAM, which TLS also needs (about 60 KB headroom
for a handshake). In esp32_ferry, 20-line bounce buffers with a 40-line draw buffer dropped the free
heap's minimum to 17 KB and HTTPS failed (mbedTLS error -141). The board logs free heap, its minimum
and the frame rate once a minute: **keep the minimum above about 40 KB.** Here it was 89 KB before
the oyster warning and 57 KB after (see "Open work").

**This project's own risks** (not yet watched for on the hardware):
- **Longer fetches.** The first fetch (NOAA, ETSS and DOH, one after another) takes about 30 s, and
  the 6-hourly ETSS + DOH fetch a good part of that: a longer window in which jitter can happen than
  esp32_ferry's single request.
- **The oyster warning's Vibrio areas:** a ~127 KB response, then a parse into polygons, the biggest
  PSRAM load of any fetch here. Now only once per restart, in the first fetch after boot; if jitter
  shows then, the remaining option is to put the body somewhere cheaper (see "Open work").
- **Full chart redraws** on new data: the 800 × 404 canvas (in PSRAM) is redrawn by `chart_raster`
  and LVGL copies it out, right after a fetch (about 360 ms on the board).

**Not tried: rebuilding the Arduino libraries with RGB-panel settings.** Espressif's RGB panel example
uses `CONFIG_SPIRAM_SPEED_120M` (with `CONFIG_IDF_EXPERIMENTAL_FEATURES`),
`CONFIG_SPIRAM_FETCH_INSTRUCTIONS`, `CONFIG_SPIRAM_RODATA`, `CONFIG_ESP32S3_DATA_CACHE_LINE_64B`
and `CONFIG_LCD_RGB_ISR_IRAM_SAFE`; turning off `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` would move
Wi-Fi out of PSRAM at a cost in internal RAM. The prebuilt libraries can't take these. pioarduino can
rebuild them (`custom_sdkconfig` in `platformio.ini`), but in esp32_ferry that build failed with
`core_dir = .pio-core` inside the project (the lib builder mangles the path to ESP-IDF); it needs
the PlatformIO core dir outside the project, which the user must approve, plus about 1 GB more of
downloads and a file-based partition table (copy the Arduino core's
`tools/partitions/app3M_fat9M_16MB.csv`). Worth trying only if 13 MHz isn't good enough.

**Testing for it.** Have the user watch the screen during fetches; the double tap starts one (30 s
cooldown). For many fetches in a row, make a temporary test build with short intervals (e.g.
`Settings::etssIntervalMs` and `shellfishIntervalMs` of a minute, set in `app_settings.h`), and don't
commit it. The pixel clock can be changed at runtime with `esp_lcd_rgb_panel_set_pclk(panel, hz)`
(takes effect at the next frame); esp32_ferry's test cycled settings that way with an on-screen label
naming each. Watch the logged heap minimum at the same time.

## Open work

- Check on the hardware: colors, jitter during fetches and the redraw strip each minute (see
  "Display jitter": ask the user, it isn't logged), memory over a full day.
- Check the oyster warning on the hardware: the header text's look at 16 px.
- **LVGL 9 held back.** LVGL 9.6.1 is out (checked Dec 28, 2026); the board stays on 8.4.0 because
  9 changes the API (display driver, canvas, image formats), a larger port the user hasn't approved
  yet. The pioarduino platform (61.04.00) and ArduinoJson were current then.
- **The internal heap's low point dropped with the oyster warning.** On the board (Dec 10, 2026),
  right after the first fetch (NOAA, ETSS and DOH, 30 s in all): heap 125.7 KB free, but the lowest
  point since start was 57.5 KB, down from about 89 KB before the feature (PSRAM 6.86 MB free,
  unchanged). The likely cause is the ~127 KB Vibrio areas response: the body is a `std::string`
  grown while downloading, and the parse builds the polygons, both while other buffers are live.
  Still a working margin, and the daily reboot starts clean, but watch the low point over a full day.
  **Done:** the Vibrio areas are now fetched only once per restart (`9b3e8e7`), so that peak happens
  once a day instead of every 6 hours and on every double tap. The logged minimum is since start, so
  it still reads about 57.5 KB after the boot fetch (board, Dec 10, 2026); what it should show now is
  that it doesn't fall further during the day. Remaining fixes, if the low point needs to rise:
  - put the response body in PSRAM (a PSRAM allocator for the body string, or `reserve` from
    `getSize()` with a PSRAM-backed buffer), as `json_memory` already does for ArduinoJson;
  - ask DOH for coarser Vibrio polygons (`maxAllowableOffset` 0.0003 is ~107 KB; with a strict
    inside test, no tolerance, it moved 37 beaches across an edge; re-run the all-beaches comparison
    with the 100 m tolerance before changing it).
