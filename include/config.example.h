// Settings for the tide chart. Copy this file to config.local.h (which git ignores) and fill in your
// own values. Changing a setting means rebuilding and reflashing.
#pragma once

// ---- Wi-Fi ----
// The 2.4 GHz networks the board may join, as {"name", "password"} pairs: one, or several for a
// board that moves between places. At start-up and after a drop, the board scans and joins the
// strongest of these in range, trying the next if that fails. Use "" as the password for an open
// network. Delete the lines you don't need, and keep the backslash at the end of each line.
#define CONFIG_WIFI_NETWORKS { \
    {"your-wifi-name",        "your-wifi-password"}, \
    {"your-second-wifi-name", "your-second-wifi-password"}, \
}

// ---- Station ----
// NOAA station ID, from https://tidesandcurrents.noaa.gov (the station's page shows it).
// Examples: 9447130 Seattle, WA; 9445958 Bremerton, WA; 9445882 Eagle Harbor, WA (a subordinate
// station: its curve is modeled from Seattle's).
#define CONFIG_STATION_ID "9447130"
// Optional: the name shown at the top left. Left out, NOAA's name for the station is used.
// #define CONFIG_STATION_NAME "Seattle"

// ---- Time zone ----
// A POSIX TZ rule (not an IANA name such as "America/Los_Angeles"; the board has no time zone
// database). Examples:
//   "PST8PDT,M3.2.0,M11.1.0"   US Pacific        "MST7MDT,M3.2.0,M11.1.0"   US Mountain
//   "CST6CDT,M3.2.0,M11.1.0"   US Central        "EST5EDT,M3.2.0,M11.1.0"   US Eastern
//   "AKST9AKDT,M3.2.0,M11.1.0" Alaska            "HST10"                    Hawaii
// The chart shows today and tomorrow in this zone; the daily reboot and the screen's off hours
// follow it too.
#define CONFIG_TIMEZONE "PST8PDT,M3.2.0,M11.1.0"

// ---- Chart ----
// "english" (feet) or "metric" (meters)
#define CONFIG_UNITS "english"
// NOAA's height baseline. Subordinate stations support only "MLLW".
#define CONFIG_DATUM "MLLW"
// Optional: mean sea level in the chart's units and datum. Draws a dashed MSL line, with the
// shading blue above it and sand-colored below. Seattle's MSL is 6.64 ft above MLLW (NOAA's datums
// page for the station gives MSL and MLLW; subtract them).
// #define CONFIG_MEAN_SEA_LEVEL 6.64
// Optional: height between grid lines (default 2 ft, or 0.5 m)
// #define CONFIG_GRID_STEP 2
// Optional: tides strictly below LOW or above HIGH get a colored badge (red highs, purple lows)
// #define CONFIG_EXTREME_LOW  -3.0
// #define CONFIG_EXTREME_HIGH 13.0
// How often the observed water level is fetched, in milliseconds (at least 6 minutes: NOAA
// publishes every 6)
#define CONFIG_OBSERVATION_INTERVAL_MS (15 * 60 * 1000)

// ---- Storm surge forecast (ETSS) ----
// Optional: a height in the chart's units. Every 6 hours the NWS storm surge forecast (ETSS) is
// fetched; when it differs from a coming high or low by at least this much, it is drawn as a muted
// red dashed line and those highs and lows show forecast values ("12.4* ft"). Left out, ETSS is off
// and nothing is fetched from slosh.nws.noaa.gov. Suggested: 1.0–1.5 ft (0.3–0.45 m). For a
// subordinate station the threshold applies to its own heights, which scale the surge by its height
// ratios: with ratios above 1, raise it by about the same factor.
// #define CONFIG_ETSS_THRESHOLD 1.25
// Optional: NOAA ID of the ETSS station to use. Left out, the nearest one with observations and
// tides (for a subordinate station, nearest its reference station). The log names the one chosen.
// #define CONFIG_ETSS_STATION "9447130"

// ---- Oyster warning (Washington State) ----
// Optional: a line in the header saying whether oysters may be harvested at one beach, from the
// Washington State Department of Health's shellfish data (biotoxin and pollution closures; README,
// "Oyster warning"). Set both or neither. Fetched every 6 hours and on a double tap.
// The DOH biotoxin closure zones (ZONEIDs) over and next to the beach, comma-separated:
// #define CONFIG_SHELLFISH_ZONES "91.01"  // Alki (Seattle)
// The DOH beach (BEACHID) whose pollution classification and position are checked:
// #define CONFIG_SHELLFISH_BEACH 292      // Lincoln Park (Seattle)

// ---- Daily reboot ----
// The board restarts once a day at this local time (24-hour clock), as a clean slate.
#define CONFIG_DAILY_REBOOT_HOUR   4
#define CONFIG_DAILY_REBOOT_MINUTE 0

// ---- Screen off at night ----
// The backlight is off from OFF to ON, local time (24-hour clock), with the screen black behind it.
// A double tap wakes it (and refreshes) until the next OFF time. Set both times the same to keep
// the screen on all the time. The default is midnight to 6:00 AM.
#define CONFIG_SCREEN_OFF_HOUR   0
#define CONFIG_SCREEN_OFF_MINUTE 0
#define CONFIG_SCREEN_ON_HOUR    6
#define CONFIG_SCREEN_ON_MINUTE  0

// ---- Touchscreen ----
// A double tap fetches the latest data. Double taps within this time (milliseconds) of the last
// double-tap refresh are ignored; scheduled fetches don't count toward it.
#define CONFIG_TOUCH_REFRESH_COOLDOWN_MS (30 * 1000)

// ---- Network name ----
// Optional: the name the board gives your router (shown in its device list). Letters, digits and
// hyphens only. Left out, the board uses Arduino's default (esp32s3-<part of the MAC address>).
// #define CONFIG_HOSTNAME "your-device-name"
