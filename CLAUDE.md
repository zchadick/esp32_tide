# CLAUDE.md

Guidance for Claude Code when working in this repository.

## What this is

A standalone NOAA tide chart for the Waveshare ESP32-S3-Touch-LCD-7. The tide logic and the chart
are ported from the MagicMirror² module [MMM-TideChartSVG](https://github.com/zchadick/MMM-TideChartSVG),
and its behavior should match that module unless a difference is listed below. The board code
(display, touch, Wi-Fi, night hours, daily reboot) comes from the sister project
[esp32_ferry](https://github.com/zchadick/esp32_ferry), which brought up the same board.

**Hardware:** ESP32-S3 (16 MB flash, 8 MB OPI PSRAM). 800×480 RGB parallel panel (ST7262) with a
GT911 touch controller on I2C (address 0x5D, shared with the CH422G). The CH422G IO expander drives
touch reset (EXIO1), the backlight (EXIO2, on/off only), LCD reset (EXIO3) and SD chip select (EXIO4).
The touch version is required for double tap to fetch.

**Scope.** Keep it extremely simple:
- One station. Settings are compile-time only (`include/config.local.h`); reflashing to change them
  is fine.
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
    biotoxin closure zones and beach by ID, and the lists of temporary polluted areas and Vibrio
    advisory areas (fetched whole and checked on the device), every 6 hours and on double tap. No
    location or other data is sent.

  Anything new that would send data off the device needs the user's approval first.
- The serial log goes only to the USB cable. Nothing is logged to flash or sent over the network.

## Layout

| Path | What |
|---|---|
| `lib/tide_core/` | Tide logic and chart layout, plain C++17 with no hardware code. Unit-tested on the host. |
| `lib/sim_support/` | Recording names for NOAA and ETSS responses (simulator replay and the tests' stand-in NOAA). |
| `src/ui/` | The LVGL screen, shared by the board and the simulator. `src/ui/fonts/` is generated (see below). |
| `src/sim/` | Desktop simulator: headless LVGL display → PNG, curl or replayed HTTP, `main`. |
| `src/board/` | Board firmware: `display` (CH422G, RGB panel, LVGL driver), `network` (Wi-Fi, SNTP, HTTPS), `touch` (GT911), `main` (UI loop and network task). |
| `include/` | `config.example.h` (committed), `config.local.h` (git-ignored), `app_settings.h`, `lv_conf.h`, `noaa_root_ca.h`, `etss_root_ca.h`. |
| `test/` | Unity tests (`test_*/test_main.cpp`), `fake_noaa.h`, and `fixtures/`: real NOAA responses copied from MMM-TideChartSVG's tests. |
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
- `tide_service`: the fetch cycles as one polled loop: the startup step (name and offsets), daily
  predictions (00:01, hourly retry), observations (every `CONFIG_OBSERVATION_INTERVAL_MS`), and
  the ETSS surge forecast (every 3 h, when a threshold is set; `etssVisible` is decided when ETSS
  data or new predictions arrive), and `requestRefresh` for the double tap (all three).
- `chart_model`: the port of `lib/chartSvg.js`. Instead of SVG it returns every element's position
  (`Chart`), plus `shownExtremes`, `etssShown`, `overlayState`, `observationNote`. The `Geometry`
  defaults are the module's 400 × 400, which the tests use; `src/ui` passes the screen's.
- `chart_raster`: draws the chart's graphics (shading, grid, curves, points, now-line and dot) into
  an RGB565 buffer, anti-aliased, with the module's CSS colors. `changedColumns` gives the strip to
  redraw when "now" moves.
- `screen_schedule`, `manual_refresh`, `wifi_problem`: from esp32_ferry (local time instead of
  Seattle time).
- `platform.h`: the injected `HttpGet`, `HttpPost` (ETSS only), `Clock` and `Logger`.

### The screen (`src/ui/ui.cpp`)

- Header: the station name (MagicMirror's module header: uppercase, grey, rule under it; `*` for a
  modeled curve), the date and time at the right (the colon blinks each second: a background-colored
  box covers it in odd seconds, `clockColonShown`).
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
flags override `config.local.h` only for settings it leaves out.

Simulator frames go to `sim_out/` (git-ignored): `latest.png`, `frames/<local time>.png`, and
`index.html`, a viewer that reloads the latest frame. The chat panel can't show embedded local
images, so link the file for the user instead.

Board setup, the UART1/UART2 switch, the serial port and flashing work exactly as in esp32_ferry's
README and CLAUDE.md ("Building and flashing the board"); the same pinned toolchain is used here.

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

## Things that differ from MMM-TideChartSVG

- **Time zone** is a POSIX TZ rule (`CONFIG_TIMEZONE`, e.g. `"PST8PDT,M3.2.0,M11.1.0"`), not an IANA
  name, and is required (the board has no zone of its own).
- **Settings** are compile-time `#define`s in `config.local.h`. `stationName` is
  `CONFIG_STATION_NAME`; `width`, `height` and `overlayUpdateInterval` aren't settings (the chart
  fills the screen, and the overlay moves once a minute).
- **ETSS** settings are `CONFIG_ETSS_THRESHOLD` and `CONFIG_ETSS_STATION`.
- **Header** also shows the date and time at the right (the board has no other clock).
- **Loading:** the station name turns yellow while a fetch runs (at least 2 s), in place of the
  module's "Loading tides…" status after the first data.
- **Double tap** fetches predictions, observations and the ETSS forecast right away, with a 30 s cooldown (as
  esp32_ferry).
- **Requests** run one after another, not in parallel.
- **Night hours, daily reboot, Wi-Fi messages and the MAC address notice** come from esp32_ferry.
- **The now label** steps up or down out of the way of the highs' and lows' labels (`clearTop`); the
  module lets them overlap.
- **Sizes:** the chart is 800 × 404 with labels at 20 px and lines 1.5× the module's widths.

## Gotchas

- **TLS:** NOAA's API chains to *DigiCert Global Root G2* (until 2038), in `include/noaa_root_ca.h`.
  ETSS (`slosh.nws.noaa.gov`, Let's Encrypt YR1 → ISRG Root YR, sent cross-signed by *ISRG Root X1*)
  is checked against ISRG Root X1 (until 2035) in `include/etss_root_ca.h`; if Let's Encrypt stops
  sending the cross-signed certificate, add ISRG Root YR. Each host is checked against its own root
  only. The simulator writes both to `sim_out/` for curl. macOS's curl and LibreSSL fall back to the
  system roots, so check a root with Python's `ssl` (`create_default_context(cafile=...)`) instead.
- **ArduinoJson 7** stores short decimals as `float` (1.02 comes back as 1.0199999); tests compare
  with a tolerance.
- **ArduinoJson 7 arrays are linked lists:** `array[i]` walks from the start, so loop with
  iterators. Indexing ETSS's three 2200-entry arrays tripped the board's task watchdog (fine on the
  Mac).
- **LVGL on macOS:** the `sim` target needs `lib_archive = no`.
- **Display jitter, internal RAM budget, the 13 MHz pixel clock:** see esp32_ferry's CLAUDE.md
  ("Display jitter"). The display code is unchanged from there. Keep continuous animations off the
  screen (the clock's colon blink is the one exception: a few pixels once a second); the chart only
  redraws on new data and in a narrow strip each minute.
- **Reading the board's flash** over the CH343 at 460800–921600 baud failed with "serial noise";
  small reads at 115200 work.

## Open work

- Check on the hardware: colors, the redraw strip each minute (jitter?), memory over a full day.
