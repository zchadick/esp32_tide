// NOAA CO-OPS Tides & Currents: request URLs and response parsing (ported from MMM-TideChartSVG
// lib/noaa.js). Requests use UTC (time_zone=gmt); results are UTC ms and heights.
// Parsers return false with an error message rather than throwing.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tide {

extern const char* const API_BASE;
extern const char* const METADATA_BASE;
constexpr int64_t REFERENCE_MARGIN_MS = 24LL * 60 * 60 * 1000;  // extra reference data on each side of the window

struct Point {
  int64_t t = 0;   // UTC ms
  double v = 0;    // height in the chart's units and datum
  char type = 0;   // 'H' or 'L' for highs and lows, else 0
};
using Points = std::vector<Point>;

// What a request needs from the settings
struct StationQuery {
  std::string stationID;
  std::string datum = "MLLW";
  std::string units = "english";  // or "metric"
};

// A subordinate station's corrections (tidepredoffsets type "S", ratio heights)
struct Offsets {
  std::string referenceID;
  double timeHigh = 0, timeLow = 0;    // minutes
  double ratioHigh = 1, ratioLow = 1;  // height ratios
};

// "20261109 08:00" (UTC)
std::string noaaDate(int64_t utc);
// "2026-11-09 13:44" (UTC) → ms
bool parseNoaaTime(const std::string& text, int64_t& out);

// The 6-minute curve and the highs/lows over start…end
std::string curveUrl(const StationQuery& q, int64_t start, int64_t end);
std::string hiloUrl(const StationQuery& q, int64_t start, int64_t end);
// Observed water level (6-minute, preliminary) over start…end
std::string observationUrl(const StationQuery& q, int64_t start, int64_t end);
std::string stationUrl(const std::string& stationID);
std::string offsetsUrl(const std::string& stationID);

// Predictions JSON → points (with `type` for highs and lows). NOAA reports problems as
// { "error": { "message" } }, often with HTTP 200.
bool parsePredictions(const std::string& body, Points& out, std::string& error);
// Observed water level JSON → points, skipping readings with no value
bool parseObservations(const std::string& body, Points& out, std::string& error);
// Station metadata → "Bremerton, WA" (or just the name); "" if missing
std::string parseStationName(const std::string& body);
// Station metadata → its location (the ETSS surge forecast picks the nearest ETSS station)
bool parseStationLocation(const std::string& body, const std::string& stationID, double& lat, double& lon,
                          std::string& error);
// Offsets → subordinate = false for a station with its own predictions, else the corrections.
// Added-feet ("A") corrections and incomplete offsets are errors.
bool parseOffsets(const std::string& body, const std::string& stationID, bool& subordinate, Offsets& out,
                  std::string& error);

}  // namespace tide
