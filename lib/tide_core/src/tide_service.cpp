#include "tide_service.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "chart_model.h"
#include "subordinate.h"

namespace tide {

TideService::TideService(Settings settings, HttpGet http, Clock clock, Logger log, HttpPost post)
    : settings_(std::move(settings)),
      http_(std::move(http)),
      clock_(std::move(clock)),
      log_(std::move(log)),
      post_(std::move(post)) {}

namespace {

bool received(HttpResponse response, const char* source, const char* what, std::string& body, std::string& error,
              bool& noResponse) {
  if (!response.reached) {
    error = std::string(source) + ": no response (" + what + ")";
    noResponse = true;
    return false;
  }
  if (!response.ok()) {
    error = std::string(source) + ": HTTP " + std::to_string(response.status);
    return false;
  }
  body = std::move(response.body);
  return true;
}

}  // namespace

bool TideService::get(const std::string& url, const char* what, std::string& body, std::string& error, bool& noResponse,
                      const char* source) {
  return received(http_(url), source, what, body, error, noResponse);
}

bool TideService::loadStation(std::string& error, bool& noResponse) {
  if (stationLoaded_) return true;
  if (stationFailedThisPoll_) {
    error = state_.error.empty() ? "NOAA: station lookup failed" : state_.error;
    return false;
  }
  const std::string& id = settings_.query.stationID;
  std::string stationBody, offsetsBody;
  bool sub = false;
  Offsets offsets;
  const bool ok = get(stationUrl(id), "station", stationBody, error, noResponse) &&
                  get(offsetsUrl(id), "offsets", offsetsBody, error, noResponse) &&
                  parseOffsets(offsetsBody, id, sub, offsets, error);
  if (ok && sub && settings_.query.datum != "MLLW") {
    error = "Station " + id + " is a subordinate station: NOAA publishes its predictions only with datum \"MLLW\", but the config sets datum \"" +
            settings_.query.datum + "\". Set the datum to \"MLLW\".";
  } else if (ok) {
    stationName_ = parseStationName(stationBody);
    subordinate_ = sub;
    offsets_ = offsets;
    stationLoaded_ = true;
    log_(LogLevel::Info, "station " + id + ": " + (stationName_.empty() ? "(no name)" : stationName_) +
                             (sub ? ", subordinate to " + offsets.referenceID : ""));
    return true;
  }
  stationFailedThisPoll_ = true;
  return false;
}

bool TideService::fetchTides(int64_t now, std::string& error, bool& noResponse) {
  if (!loadStation(error, noResponse)) return false;
  const ChartWindow window = chartWindow(now, settings_.zone);
  const StationQuery& q = settings_.query;
  std::string body;
  Points curve, hilo;
  if (!subordinate_) {
    if (!get(curveUrl(q, window.start, window.end), "predictions", body, error, noResponse) ||
        !parsePredictions(body, curve, error))
      return false;
    if (!get(hiloUrl(q, window.start, window.end), "highs and lows", body, error, noResponse) ||
        !parsePredictions(body, hilo, error))
      return false;
  } else {
    StationQuery ref = q;
    ref.stationID = offsets_.referenceID;
    const int64_t from = window.start - REFERENCE_MARGIN_MS;
    const int64_t to = window.end + REFERENCE_MARGIN_MS;
    Points refCurve, refHilo;
    if (!get(hiloUrl(q, window.start, window.end), "highs and lows", body, error, noResponse) ||
        !parsePredictions(body, hilo, error))
      return false;
    if (!get(curveUrl(ref, from, to), "reference predictions", body, error, noResponse) ||
        !parsePredictions(body, refCurve, error))
      return false;
    if (!get(hiloUrl(ref, from, to), "reference highs and lows", body, error, noResponse) ||
        !parsePredictions(body, refHilo, error))
      return false;
    if (!modelCurve(refCurve, refHilo, offsets_, window.start, window.end, curve, error)) return false;
  }
  state_.hasData = true;
  state_.stationName = stationName_;
  state_.modeled = subordinate_;
  state_.window = window;
  state_.curve = std::move(curve);
  state_.hilo = std::move(hilo);
  return true;
}

bool TideService::fetchObservations(int64_t now, std::string& error) {
  bool noResponse = false;
  if (!loadStation(error, noResponse)) return false;
  const ChartWindow window = chartWindow(now, settings_.zone);
  const StationQuery& q = settings_.query;
  std::string body;
  Points observations;
  if (!subordinate_) {
    if (!get(observationUrl(q, window.start, now), "observations", body, error, noResponse) ||
        !parseObservations(body, observations, error))
      return false;
  } else {
    StationQuery ref = q;
    ref.stationID = offsets_.referenceID;
    Points refObs, refHilo;
    if (!get(observationUrl(ref, window.start - REFERENCE_MARGIN_MS, now), "reference observations", body, error,
             noResponse) ||
        !parseObservations(body, refObs, error))
      return false;
    if (!get(hiloUrl(ref, window.start - REFERENCE_MARGIN_MS, window.end + REFERENCE_MARGIN_MS), "reference highs and lows",
             body, error, noResponse) ||
        !parsePredictions(body, refHilo, error))
      return false;
    for (const Point& p : correctPoints(refObs, refHilo, offsets_)) {
      if (p.t >= window.start && p.t <= now) observations.push_back(p);
    }
  }
  state_.observations = std::move(observations);
  if (!state_.observations.empty()) {
    state_.latestObservedAt = std::max(state_.latestObservedAt, state_.observations.back().t);
  }
  return true;
}

bool TideService::chooseEtssStation(std::string& error) {
  if (!settings_.etssStation.empty()) {
    etssID_ = settings_.etssStation;
    log_(LogLevel::Info, "ETSS station " + etssID_ + " (set in config)");
    return true;
  }
  // For a subordinate station, the one nearest its reference station
  const std::string anchor = subordinate_ ? offsets_.referenceID : settings_.query.stationID;
  bool noResponse = false;
  std::string body;
  std::vector<EtssStation> stations;
  double lat = 0, lon = 0;
  EtssChoice choice;
  if (!get(ETSS_STATION_LIST_URL, "ETSS station list", body, error, noResponse, "ETSS") ||
      !parseEtssStationList(body, stations, error))
    return false;
  if (!get(stationUrl(anchor), "station location", body, error, noResponse) ||
      !parseStationLocation(body, anchor, lat, lon, error))
    return false;
  if (!nearestEtssStation(stations, lat, lon, choice, error)) return false;
  etssID_ = choice.id;
  char km[16];
  snprintf(km, sizeof km, "%.1f", choice.km);
  log_(LogLevel::Info, "ETSS station " + etssID_ + " (" + choice.name + ", " + km + " km away)");
  return true;
}

// The ETSS-adjusted curve from the window's start to a day past its end (so it still covers the window
// after midnight, until the next ETSS fetch). A subordinate station: the reference station's prediction
// plus the offset, then the subordinate corrections (so the height ratio scales the surge too).
bool TideService::fetchEtss(int64_t now, std::string& error) {
  bool noResponse = false;
  if (!loadStation(error, noResponse)) return false;
  if (!etssChosen_) {
    if (!chooseEtssStation(error)) return false;
    etssChosen_ = true;
  }
  const ChartWindow window = chartWindow(now, settings_.zone);
  const int64_t start = window.start;
  const int64_t end = window.end + DAY_MS;
  const double scale = settings_.query.units == "metric" ? FEET_TO_METERS : 1;
  std::string body;
  EtssOffsets offsets;
  auto fetchOffsets = [&] {
    if (!post_) {
      error = "ETSS: no HTTP POST";
      return false;
    }
    return received(post_(ETSS_DATA_URL, etssDataForm(etssID_)), "ETSS", "station data", body, error, noResponse) &&
           parseEtssOffsets(body, etssID_, offsets, error);
  };
  Points curve;
  if (!subordinate_) {
    Points predictions;
    if (!get(curveUrl(settings_.query, start, end), "predictions", body, error, noResponse) ||
        !parsePredictions(body, predictions, error) || !fetchOffsets())
      return false;
    curve = adjustCurve(predictions, offsets, scale);
  } else {
    StationQuery ref = settings_.query;
    ref.stationID = offsets_.referenceID;
    Points refCurve, refHilo;
    if (!get(curveUrl(ref, start - REFERENCE_MARGIN_MS, end + REFERENCE_MARGIN_MS), "reference predictions", body,
             error, noResponse) ||
        !parsePredictions(body, refCurve, error))
      return false;
    if (!get(hiloUrl(ref, start - REFERENCE_MARGIN_MS, end + REFERENCE_MARGIN_MS), "reference highs and lows", body,
             error, noResponse) ||
        !parsePredictions(body, refHilo, error) || !fetchOffsets())
      return false;
    curve = correctPoints(adjustCurve(refCurve, offsets, scale), refHilo, offsets_);
  }
  Points shown;
  for (const Point& p : curve) {
    if (p.t >= start && p.t <= end) shown.push_back(p);
  }
  if (shown.empty()) {
    error = "ETSS: station " + etssID_ + "'s forecast doesn't cover the chart";
    return false;
  }
  state_.etss = std::move(shown);
  return true;
}

// The DOH requests. Zones, the beach and the polluted areas are all or nothing: one failure keeps the
// last result. The Vibrio areas are fetched only until they work once (normally at boot), and only
// the answer for the beach is kept; their failure leaves the Vibrio note off and doesn't fail the rest.
bool TideService::fetchShellfish(int64_t now, std::string& error) {
  bool noResponse = false;
  std::string body;
  std::vector<ShellfishZone> zones;
  ShellfishBeach beach;
  std::vector<Polygon> polluted;
  if (!get(dohZonesUrl(settings_.shellfishZones), "biotoxin zones", body, error, noResponse, "DOH") ||
      !parseDohZones(body, zones, error))
    return false;
  if (!get(dohBeachUrl(settings_.shellfishBeach), "beach", body, error, noResponse, "DOH") ||
      !parseDohBeach(body, beach, error))
    return false;
  if (!get(DOH_POLLUTED_URL, "polluted areas", body, error, noResponse, "DOH") ||
      !parseDohPolygons(body, polluted, error))
    return false;
  body = std::string();  // let go of the polluted areas' response before the big one
  if (!vibrioKnown_ && beach.hasPosition) {
    // In its own scope, so the ~127 KB response and the polygons are freed as soon as it's answered
    std::string vibrioBody, vibrioError;
    std::vector<Polygon> vibrio;
    if (get(DOH_VIBRIO_URL, "Vibrio areas", vibrioBody, vibrioError, noResponse, "DOH") &&
        parseDohPolygons(vibrioBody, vibrio, vibrioError)) {
      vibrioArea_ = inVibrioArea(beach, vibrio);
      vibrioKnown_ = true;
      log_(LogLevel::Info, std::string("DOH Vibrio areas: the beach is ") + (vibrioArea_ ? "in one" : "not in one") +
                               " (kept until the next restart)");
    } else {
      log_(LogLevel::Warn, "DOH Vibrio areas unavailable, retrying with the next DOH fetch: " + vibrioError);
    }
  }
  for (const std::string& id : settings_.shellfishZones) {
    if (std::none_of(zones.begin(), zones.end(), [&](const ShellfishZone& z) { return z.id == id; })) {
      log_(LogLevel::Warn, "DOH: no biotoxin zone " + id + " (check CONFIG_SHELLFISH_ZONES)");
    }
  }
  if (!beach.found) {
    log_(LogLevel::Warn, "DOH: no beach " + std::to_string(settings_.shellfishBeach) + " (check CONFIG_SHELLFISH_BEACH)");
  }
  state_.oysters = assessOysters(settings_.shellfishZones, zones, beach, polluted, vibrioArea_, now);
  return true;
}

void TideService::updateEtssVisible(int64_t now) {
  state_.etssVisible = settings_.etss && etssShown(state_.hilo, state_.etss, now, settings_.etssThreshold);
}

bool TideService::poll() {
  const int64_t now = clock_();
  bool changed = false;
  stationFailedThisPoll_ = false;

  if (now >= nextTides_) {
    std::string error;
    bool noResponse = false;
    if (fetchTides(now, error, noResponse)) {
      state_.lastFetchFailed = false;
      state_.lastFetchNoResponse = false;
      state_.error.clear();
      nextTides_ = nextDailyRefresh(now, settings_.zone);
      updateEtssVisible(now);
      log_(LogLevel::Info, "predictions: " + std::to_string(state_.curve.size()) + " points, " +
                               std::to_string(state_.hilo.size()) + " highs and lows; next at " +
                               formatLogTime(nextTides_, settings_.zone));
    } else {
      state_.lastFetchFailed = true;
      state_.lastFetchNoResponse = noResponse;
      state_.error = error;
      nextTides_ = now + RETRY_MS;
      log_(LogLevel::Error, "Fetch failed, retrying in 1 hour: " + error);
    }
    changed = true;
  }

  if (now >= nextObservations_) {
    nextObservations_ = now + settings_.observationIntervalMs;
    std::string error;
    if (fetchObservations(now, error)) {
      if (observationsFailing_) log_(LogLevel::Info, "Observed water level: working again");
      observationsFailing_ = false;
      changed = true;
    } else {
      if (!observationsFailing_) {
        log_(LogLevel::Warn, "Observed water level unavailable, retrying every " +
                                 std::to_string(settings_.observationIntervalMs / MINUTE_MS) + " min: " + error);
      }
      observationsFailing_ = true;
    }
  }

  if (settings_.etss && now >= nextEtss_) {
    nextEtss_ = now + settings_.etssIntervalMs;
    std::string error;
    if (fetchEtss(now, error)) {
      if (etssFailing_) log_(LogLevel::Info, "ETSS surge forecast: working again");
      etssFailing_ = false;
      updateEtssVisible(now);
      log_(LogLevel::Info, "ETSS surge forecast: " + std::to_string(state_.etss.size()) + " points, " +
                               (state_.etssVisible ? "shown" : "not shown"));
      changed = true;
    } else {
      if (!etssFailing_) {
        log_(LogLevel::Warn, "ETSS surge forecast unavailable, retrying every " +
                                 std::to_string(settings_.etssIntervalMs / MINUTE_MS) + " min: " + error);
      }
      etssFailing_ = true;
    }
  }

  if (settings_.shellfish && now >= nextShellfish_) {
    nextShellfish_ = now + settings_.shellfishIntervalMs;
    std::string error;
    if (fetchShellfish(now, error)) {
      if (shellfishFailing_) log_(LogLevel::Info, "DOH shellfish data: working again");
      shellfishFailing_ = false;
      log_(LogLevel::Info, "DOH shellfish data: " + describeOysters(state_.oysters));
      changed = true;
    } else {
      if (!shellfishFailing_) {
        log_(LogLevel::Warn, "DOH shellfish data unavailable, retrying every " +
                                 std::to_string(settings_.shellfishIntervalMs / MINUTE_MS) + " min: " + error);
      }
      shellfishFailing_ = true;
    }
  }
  return changed;
}

void TideService::requestRefresh() {
  nextTides_ = 0;
  nextObservations_ = 0;
  nextEtss_ = 0;
  nextShellfish_ = 0;
}

int64_t TideService::nextDue() const {
  int64_t due = std::min(nextTides_, nextObservations_);
  if (settings_.etss) due = std::min(due, nextEtss_);
  if (settings_.shellfish) due = std::min(due, nextShellfish_);
  return due;
}

}  // namespace tide
