// When and what to fetch (ported from MMM-TideChartSVG lib/fetchCycle.js and the fetch functions in
// lib/noaa.js), run as one polled loop rather than timers:
//  - the startup step (station name and offsets): on the first fetch, and on each fetch until it works;
//  - predictions: at start; after a success, again at the next 00:01 local time; after a failure,
//    every hour until it works;
//  - observed water level: at start, then every observation interval, whether or not it worked.
//    Failures keep the last readings and are logged only when they start and end.
//  - the ETSS surge forecast (when a threshold is set): at start, then every 6 hours, the same way
//    (MMM-TideChartSVG node_helper.js and lib/etss.js, which fetch every 3 hours). The ETSS station is
//    chosen once, retried on each fetch until it works.
//  - the oyster warning's DOH data (when zones and a beach are set; shellfish.h): at start, then every
//    6 hours, the same way. A failure keeps the last result (shown until it is 24 hours old). The
//    Vibrio areas only until they work once: the answer is kept until the next restart.
// A double tap (requestRefresh) fetches them all right away.
#pragma once

#include <cstdint>
#include <string>

#include "etss.h"
#include "noaa.h"
#include "platform.h"
#include "shellfish.h"
#include "tide_time.h"

namespace tide {

constexpr int64_t RETRY_MS = HOUR_MS;

struct Settings {
  StationQuery query;
  TimeZone zone;
  int64_t observationIntervalMs = 15 * MINUTE_MS;  // at least 6 minutes (NOAA publishes every 6)
  bool etss = false;           // fetch the ETSS surge forecast (a threshold is set)
  double etssThreshold = 0;    // show it when it differs from a coming high/low by this much (chart units)
  std::string etssStation;     // NOAA ID of the ETSS station, or "" for the nearest
  int64_t etssIntervalMs = ETSS_INTERVAL_MS;
  bool shellfish = false;                  // fetch the oyster warning's DOH data
  std::vector<std::string> shellfishZones; // DOH biotoxin ZONEIDs ("91.01")
  int shellfishBeach = 0;                  // DOH BEACHID
  int64_t shellfishIntervalMs = SHELLFISH_INTERVAL_MS;
};

struct TideState {
  bool hasData = false;      // predictions have loaded at least once
  std::string stationName;   // NOAA's name ("Bremerton, WA"), or "" if NOAA has none
  bool modeled = false;      // subordinate station: the curve is modeled from the reference station's
  ChartWindow window;        // the predictions' window
  Points curve;              // 6-minute predictions (modeled for a subordinate station)
  Points hilo;               // predicted highs and lows
  Points observations;       // observed water level, from the window's start to the latest reading
  int64_t latestObservedAt = 0;  // the newest reading ever seen (for the "not updated since" note)
  Points etss;               // the ETSS-adjusted curve, from the window's start to a day past its end
  bool etssVisible = false;  // draw it: decided when ETSS data or new predictions arrive (etssShown)
  OysterStatus oysters;      // the latest successful DOH fetch (oysterMessage turns it into text)

  bool lastFetchFailed = false;      // the latest predictions fetch failed
  bool lastFetchNoResponse = false;  // ...with no response at all (no network, DNS, TLS, timeout)
  std::string error;
};

class TideService {
 public:
  // `post` is needed only for the ETSS surge forecast
  TideService(Settings settings, HttpGet http, Clock clock, Logger log, HttpPost post = nullptr);

  // Run whichever fetches are due. Returns true if the state changed.
  bool poll();
  // Fetch predictions, observations, the ETSS forecast and the DOH data at the next poll (the double tap)
  void requestRefresh();
  // When the next fetch is due (UTC ms)
  int64_t nextDue() const;

  const TideState& state() const { return state_; }

 private:
  bool get(const std::string& url, const char* what, std::string& body, std::string& error, bool& noResponse,
           const char* source = "NOAA");
  bool loadStation(std::string& error, bool& noResponse);
  bool fetchTides(int64_t now, std::string& error, bool& noResponse);
  bool fetchObservations(int64_t now, std::string& error);
  bool chooseEtssStation(std::string& error);
  bool fetchEtss(int64_t now, std::string& error);
  void updateEtssVisible(int64_t now);
  bool fetchShellfish(int64_t now, std::string& error);

  Settings settings_;
  HttpGet http_;
  Clock clock_;
  Logger log_;
  HttpPost post_;
  TideState state_;

  bool stationLoaded_ = false;
  bool stationFailedThisPoll_ = false;
  std::string stationName_;
  bool subordinate_ = false;
  Offsets offsets_;

  int64_t nextTides_ = 0;
  int64_t nextObservations_ = 0;
  bool observationsFailing_ = false;
  int64_t nextEtss_ = 0;
  bool etssFailing_ = false;
  bool etssChosen_ = false;
  std::string etssID_;
  int64_t nextShellfish_ = 0;
  bool shellfishFailing_ = false;
  bool vibrioKnown_ = false;  // the Vibrio areas have been fetched and checked (once per restart)
  bool vibrioArea_ = false;   // ...and the beach is in (or near) one
};

}  // namespace tide
