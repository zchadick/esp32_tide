# esp32_tide

A two-day NOAA tide chart on a 7-inch ESP32 touchscreen: today and tomorrow for one station, with
the predicted highs and lows, the observed water level, and the current height. It's a standalone
port of the MagicMirror² module
[MMM-TideChartSVG](https://github.com/zchadick/MMM-TideChartSVG), and looks and behaves like it.

**Board:** [Waveshare ESP32-S3-Touch-LCD-7](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7)
(800×480, touch). The board code comes from the sister project
[esp32_ferry](https://github.com/zchadick/esp32_ferry), and the board setup is the same.

![The screen: Seattle on Sunday at noon, with the observed water level, the storm surge forecast and extreme tide badges](docs/screen.png)

*The screen as drawn by the simulator: Seattle, Sun Nov 22, 2026 at noon, from recorded NOAA and ETSS
data, with every optional feature on (mean sea level, extreme tide badges, a low storm surge threshold
so the forecast shows). Made by `tools/readme/make_screen.sh`.*

## What it shows

- **Header:** the station's name (NOAA's, or your own), with `*` when the station is a subordinate
  station whose curve is modeled from a reference station. The date and time at the right (the
  colon blinks each second).
- **The tide curve** for today and tomorrow (local midnight to midnight). Hours already past are
  grey; the shading under the curve fades toward the bottom. With a mean sea level set, the shading
  is blue above it and sand-colored below, with a dashed MSL line.
- **Highs and lows** labeled with the time (24-hour) and height. Once the water has turned (at least
  30 minutes after an observed high or low), the label shows the observed time and height, with a
  faint dotted line from the prediction.
- **Observed water level:** a thicker grey line from midnight to the latest reading.
- **Now:** a vertical line and a dot, with the current height and an arrow (rising or falling). The
  height is the latest observation if it's under an hour old, otherwise the prediction. The label
  steps up or down out of the way of a nearby high's or low's labels.
- **Storm surge forecast** (optional): a muted red dashed line from now on, showing the water level
  the NWS storm surge model (ETSS) expects, when it differs enough from a coming high or low. Those
  highs and lows then show the forecast's time and height, marked `*` (`12.4* ft`). See
  [Storm surge forecast](#storm-surge-forecast-etss).
- **Extreme tides** (optional): heights outside a range you set sit on a red (high) or purple (low)
  pill; an outline once past.
- **Status line:** "(latest update failed)" when the last fetch failed (the chart stays), and a note
  when observations haven't updated for over 6 hours.

## Data

From NOAA's [Tides & Currents API](https://api.tidesandcurrents.noaa.gov/api/prod/) (no key
needed): predictions at start and at 00:01 each day (hourly retries after a failure), observed water
level every 15 minutes, and the station's name and type once at start. A double tap on the screen
fetches right away (at most once every 30 seconds).

Subordinate stations (NOAA publishes only their highs and lows) get a curve modeled from their
reference station, as in MMM-TideChartSVG: see its README ("Subordinate stations"). Their observed
water level is the reference station's, corrected the same way.

### Storm surge forecast (ETSS)

Works as in MMM-TideChartSVG (see its README, "Storm surge forecast (ETSS)"). Set
`CONFIG_ETSS_THRESHOLD` to a height in the chart's units. Every 3 hours the board fetches the
forecast (and on a double tap) from the [ETSS 2.0 page](https://slosh.nws.noaa.gov/etsurge2.0/)'s data files. If, at any
high or low still ahead on the chart, the forecast differs from the prediction by at least that much
(higher or lower), the forecast is drawn and those highs and lows show its values. Otherwise the
chart looks as it does without ETSS. Left out (the default), ETSS is off and nothing is fetched.
A threshold of 1.0 to 1.5 ft (0.3 to 0.45 m) shows the forecast on stormy days and stays out of
the way otherwise. For a subordinate station the threshold is compared with its own heights, and its
height ratios scale the surge too: with ratios above 1, raise the threshold by about the same factor
to show the forecast as rarely as at the reference station.

The ETSS station is the nearest one with both observations and tides (for a subordinate station,
nearest its reference station); the log names it. Set `CONFIG_ETSS_STATION` to choose another. The
forecast's offset (its forecast minus its own tide, hourly) is added to NOAA's prediction; for a
subordinate station, to the reference station's prediction before the station's corrections. ETSS
data isn't a documented API, so if it fails the chart simply goes without it.

## Settings

Copy `include/config.example.h` to `include/config.local.h` (git ignores it) and edit it:

| Setting | What |
|---|---|
| `CONFIG_WIFI_NETWORKS` | Your 2.4 GHz Wi-Fi networks, as `{"name", "password"}` pairs |
| `CONFIG_STATION_ID` | NOAA station ID (default `"9447130"`, Seattle; subordinate stations work too) |
| `CONFIG_STATION_NAME` | Optional: the header text instead of NOAA's name |
| `CONFIG_TIMEZONE` | POSIX TZ rule, e.g. `"PST8PDT,M3.2.0,M11.1.0"` (examples in the file) |
| `CONFIG_UNITS` | `"english"` (ft) or `"metric"` (m) |
| `CONFIG_DATUM` | NOAA datum, default `"MLLW"` (subordinate stations: MLLW only) |
| `CONFIG_MEAN_SEA_LEVEL` | Optional: MSL in the chart's units and datum (Seattle: 6.64 ft above MLLW). A subordinate station often has no datums; use a nearby station's |
| `CONFIG_GRID_STEP` | Optional: height between grid lines (default 2 ft / 0.5 m) |
| `CONFIG_EXTREME_LOW`, `CONFIG_EXTREME_HIGH` | Optional: tides strictly outside get a badge |
| `CONFIG_OBSERVATION_INTERVAL_MS` | Observation fetches, default 15 min (at least 6) |
| `CONFIG_ETSS_THRESHOLD` | Optional: show the [storm surge forecast](#storm-surge-forecast-etss) when it differs from a coming high or low by this much, e.g. `1.25` ft. Left out: off |
| `CONFIG_ETSS_STATION` | Optional: NOAA ID of the ETSS station to use (default: the nearest) |
| `CONFIG_DAILY_REBOOT_*` | Daily restart, default 4:00 AM local time |
| `CONFIG_SCREEN_OFF_*`, `CONFIG_SCREEN_ON_*` | Backlight off at night, default midnight–6:00 AM (a double tap wakes it) |
| `CONFIG_TOUCH_REFRESH_COOLDOWN_MS` | Minimum time between double-tap fetches, default 30 s |
| `CONFIG_HOSTNAME` | Optional: the board's name on your network |

Settings are compiled in: change them, then rebuild and flash.

## Build and flash

Needs Python 3.10+. Everything else downloads into the repo (`.venv/`, `.pio-core/`), not
system-wide.

```bash
python3 -m venv .venv
.venv/bin/pip install platformio==6.2.0
cp include/config.example.h include/config.local.h      # then edit it
.venv/bin/pio run -e esp32s3 -t upload --upload-port <port>
```

The first build downloads the board's platform and compiler (1–2 GB). Connect the board to its
**UART** USB-C port with the **UART1/UART2 switch in UART1**; see esp32_ferry's README for the
details (ports, switch, download mode, watching the log).

## Simulator and tests (macOS)

```bash
.venv/bin/pio test -e native     # unit tests (need a C++ compiler for your computer)
.venv/bin/pio run -e sim         # the simulator: draws the screen into sim_out/latest.png
.pio/build/sim/program --once    # live NOAA data, one frame
.pio/build/sim/program --replay test/fixtures --station 9445958 --at "2026-11-09 23:00"
```

## Differences from MMM-TideChartSVG

- The time zone is a POSIX TZ rule, not an IANA name.
- The chart fills the screen (no width/height settings); the now-line moves once a minute.
- The header also shows the date and time; the station name turns yellow while fetching.

## Limitations

- One station. Changing it means editing `config.local.h` and reflashing.
- Subordinate stations with "A" (added-feet) height offsets aren't supported (as in MMM-TideChartSVG).
- 2.4 GHz Wi-Fi only (the ESP32-S3 has no 5 GHz).
- The storm surge forecast is for winter storms, not hurricanes, and is no substitute for NWS
  warnings. Its data comes from the ETSS page's own files, which may change without notice.

## Privacy

The board talks only to your router (Wi-Fi, DHCP, DNS), the time servers (SNTP), NOAA's API over
HTTPS, and, only with `CONFIG_ETSS_THRESHOLD` set, the ETSS data files at `slosh.nws.noaa.gov`
over HTTPS. No analytics or other services. The serial log goes only over the USB cable.

## License

MIT. Fonts: Roboto Condensed and Font Awesome Free icons, both under the SIL Open Font License 1.1.
