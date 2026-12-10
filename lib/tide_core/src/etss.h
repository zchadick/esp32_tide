// ETSS surge forecast (ported from MMM-TideChartSVG lib/etss.js).
//
// ETSS (the NWS Extra-Tropical Storm Surge model) forecasts the total water level at about 565 NOAA
// stations: the astronomical tide plus the modeled surge plus a correction from recent observations.
// ETSS's forecast offset (total − tide, hourly) is added to NOAA's 6-minute predictions, so the result
// has the prediction's shape and NOAA's datum and units.
//
// Data comes from the ETSS 2.0 web page's own backend (slosh.nws.noaa.gov/etsurge2.0): a station list
// (CSV) and one station's data (JSON, by POST). Neither is a documented API, so ETSS is optional: the
// chart shows nothing extra when it fails. The fetches themselves are in tide_service.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "noaa.h"
#include "tide_time.h"

namespace tide {

extern const char* const ETSS_STATION_LIST_URL;
extern const char* const ETSS_DATA_URL;
constexpr int64_t ETSS_INTERVAL_MS = 6 * HOUR_MS;  // ETSS runs 4 times a day, each arriving a few hours late
                                                   // (MMM-TideChartSVG fetches every 3 hours)
constexpr double FEET_TO_METERS = 0.3048;

struct EtssStation {
  std::string id, name;
  double lat = 0, lon = 0;
  bool obs = false;   // ETSS has observations there
  bool tide = false;  // ...and tides
};

// The ETSS station to use. km < 0: set in the config.
struct EtssChoice {
  std::string id, name;
  double km = -1;
};

// One hour's forecast offset (feet): total water level minus ETSS's tide
struct EtssOffset {
  int64_t t = 0;
  double off = 0;
};
using EtssOffsets = std::vector<EtssOffset>;

// Station list CSV → stations
bool parseEtssStationList(const std::string& text, std::vector<EtssStation>& out, std::string& error);
// Great-circle distance in km
double distanceKm(double lat1, double lon1, double lat2, double lon2);
// The nearest ETSS station that has both observations and tides (without observations, ETSS can't
// correct its forecast; without tides, there's no offset)
bool nearestEtssStation(const std::vector<EtssStation>& stations, double lat, double lon, EtssChoice& out,
                        std::string& error);
// "202611222200" (UTC) → ms
bool parseEtssTime(const std::string& text, int64_t& out);
// The form to POST to ETSS_DATA_URL for a station: "st=9447130"
std::string etssDataForm(const std::string& etssID);
// ETSS station data → hourly offsets, wherever both the total and the tide are present. An unknown
// station comes back as empty arrays: an error.
bool parseEtssOffsets(const std::string& body, const std::string& etssID, EtssOffsets& out, std::string& error);
// Prediction points with the offset (times `scale`, for meters) added: interpolated linearly between
// ETSS's hours, and only where ETSS covers them (no extrapolation)
Points adjustCurve(const Points& curve, const EtssOffsets& offsets, double scale = 1);

}  // namespace tide
