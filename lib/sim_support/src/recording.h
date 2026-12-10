// Recorded NOAA responses, for the simulator's replay and the tests' stand-in NOAA. A response is
// saved under a name for what it is, not when it was asked for, so a recording can be replayed at
// any simulated time: "station-<id>.json", "offsets-<id>.json", "curve-<id>.json", "hilo-<id>.json",
// "obs-<id>.json", and for the ETSS surge forecast "etss-master.csv" (the station list) and
// "etss-<id>.json" (a station's data, by POST) (the names MMM-TideChartSVG's test fixtures use), and
// for the oyster warning's DOH data "doh-zones.json" (the configured biotoxin zones, whichever they
// are), "doh-beach-<id>.json", "doh-polluted.json" and "doh-vibrio.json".
#pragma once

#include <string>

namespace sim {

// The file name for a NOAA, ETSS or DOH request (URL, and the form for a POST), or "" if it isn't one
std::string recordingName(const std::string& url, const std::string& form = "");

// A query parameter's value (still URL-encoded), or "" if missing
std::string queryParam(const std::string& url, const std::string& name);

}  // namespace sim
