// Settings for the README's screen image (env:readme, tools/readme/make_screen.sh): Seattle, from the
// test fixtures (Nov 22-23, 2026), with every optional feature on: mean sea level, extreme tide
// badges and the storm surge forecast (a low threshold, so the fixtures' surge shows). Not for a board.
#pragma once

#define CONFIG_WIFI_NETWORKS {{"unused", "unused"}}
#define CONFIG_STATION_ID "9447130"
#define CONFIG_TIMEZONE "PST8PDT,M3.2.0,M11.1.0"
#define CONFIG_UNITS "english"
#define CONFIG_DATUM "MLLW"
#define CONFIG_MEAN_SEA_LEVEL 6.64
#define CONFIG_EXTREME_LOW -1.0
#define CONFIG_EXTREME_HIGH 11.2
#define CONFIG_ETSS_THRESHOLD 0.75
