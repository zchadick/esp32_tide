#include "noaa.h"

#include <ArduinoJson.h>

#include <cstdio>
#include <cstdlib>

#include "json_memory.h"
#include "tide_time.h"

namespace tide {

const char* const API_BASE = "https://api.tidesandcurrents.noaa.gov/api/prod/datagetter";
const char* const METADATA_BASE = "https://api.tidesandcurrents.noaa.gov/mdapi/prod/webapi/stations";

namespace {

const char* const APPLICATION = "esp32_tide";

ArduinoJson::Allocator* g_allocator = nullptr;

std::string encode(const std::string& text) {
  std::string out;
  for (unsigned char c : text) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      char hex[4];
      snprintf(hex, sizeof hex, "%%%02X", c);
      out += hex;
    }
  }
  return out;
}

std::string query(const StationQuery& q, const char* product, int64_t start, int64_t end) {
  const std::pair<const char*, std::string> params[] = {
      {"begin_date", noaaDate(start)}, {"end_date", noaaDate(end)}, {"station", q.stationID},
      {"product", product},           {"datum", q.datum},          {"time_zone", "gmt"},
      {"units", q.units},             {"format", "json"},          {"application", APPLICATION},
  };
  std::string out;
  for (const auto& p : params) out += std::string(out.empty() ? "" : "&") + p.first + "=" + encode(p.second);
  return out;
}

// Parse with the configured allocator. False (with an error) for bad JSON or NOAA's error object.
bool load(const std::string& body, JsonDocument& doc, const JsonDocument& filter, std::string& error) {
  const DeserializationError result = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (result) {
    error = std::string("NOAA: unreadable response (") + result.c_str() + ")";
    return false;
  }
  if (doc["error"].is<JsonObject>()) {
    std::string message = doc["error"]["message"] | "unknown error";
    const size_t first = message.find_first_not_of(" \t\r\n");
    const size_t last = message.find_last_not_of(" \t\r\n");
    message = first == std::string::npos ? "unknown error" : message.substr(first, last - first + 1);
    error = "NOAA: " + message;
    return false;
  }
  return true;
}

bool parsePoints(const std::string& body, const char* arrayKey, bool skipEmpty, Points& out, std::string& error,
                 const char* missing) {
  JsonDocument filter;
  filter["error"] = true;
  filter[arrayKey][0]["t"] = true;
  filter[arrayKey][0]["v"] = true;
  filter[arrayKey][0]["type"] = true;
  JsonDocument doc(jsonAllocator());
  if (!load(body, doc, filter, error)) return false;
  JsonArray items = doc[arrayKey].as<JsonArray>();
  if (items.isNull()) {
    error = missing;
    return false;
  }
  out.clear();
  out.reserve(items.size());
  for (JsonObject item : items) {
    const char* v = item["v"] | "";
    if (skipEmpty && *v == '\0') continue;
    Point p;
    if (!parseNoaaTime(item["t"] | "", p.t)) {
      error = std::string("NOAA: unexpected time ") + (item["t"] | "");
      return false;
    }
    p.v = strtod(v, nullptr);
    const char* type = item["type"] | "";
    if (*type == 'H' || *type == 'L') p.type = *type;
    out.push_back(p);
  }
  return true;
}

}  // namespace

void setJsonAllocator(ArduinoJson::Allocator* allocator) { g_allocator = allocator; }

ArduinoJson::Allocator* jsonAllocator() {
  return g_allocator ? g_allocator : ArduinoJson::detail::DefaultAllocator::instance();
}

std::string noaaDate(int64_t utc) {
  int year, month, day;
  civilFromDays(utc >= 0 ? utc / DAY_MS : (utc - DAY_MS + 1) / DAY_MS, year, month, day);
  const int64_t ms = utc - daysFromCivil(year, month, day) * DAY_MS;
  char text[20];
  snprintf(text, sizeof text, "%04d%02d%02d %02d:%02d", year, month, day, static_cast<int>(ms / HOUR_MS),
           static_cast<int>(ms % HOUR_MS / MINUTE_MS));
  return text;
}

bool parseNoaaTime(const std::string& text, int64_t& out) {
  int y, mo, d, h, mi;
  char tail;
  if (text.size() != 16 || sscanf(text.c_str(), "%4d-%2d-%2d %2d:%2d%c", &y, &mo, &d, &h, &mi, &tail) != 5) return false;
  out = utcMs(y, mo, d, h, mi);
  return true;
}

std::string curveUrl(const StationQuery& q, int64_t start, int64_t end) {
  return std::string(API_BASE) + "?" + query(q, "predictions", start, end);
}

std::string hiloUrl(const StationQuery& q, int64_t start, int64_t end) { return curveUrl(q, start, end) + "&interval=hilo"; }

std::string observationUrl(const StationQuery& q, int64_t start, int64_t end) {
  return std::string(API_BASE) + "?" + query(q, "water_level", start, end);
}

std::string stationUrl(const std::string& stationID) { return std::string(METADATA_BASE) + "/" + encode(stationID) + ".json"; }

std::string offsetsUrl(const std::string& stationID) {
  return std::string(METADATA_BASE) + "/" + encode(stationID) + "/tidepredoffsets.json";
}

bool parsePredictions(const std::string& body, Points& out, std::string& error) {
  return parsePoints(body, "predictions", false, out, error, "NOAA: response has no predictions");
}

bool parseObservations(const std::string& body, Points& out, std::string& error) {
  return parsePoints(body, "data", true, out, error, "NOAA: response has no water level data");
}

std::string parseStationName(const std::string& body) {
  JsonDocument filter;
  filter["stations"][0]["name"] = true;
  filter["stations"][0]["state"] = true;
  JsonDocument doc(jsonAllocator());
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return "";
  JsonObject station = doc["stations"][0];
  const std::string name = station["name"] | "";
  const std::string state = station["state"] | "";
  if (name.empty()) return "";
  return state.empty() ? name : name + ", " + state;
}

bool parseStationLocation(const std::string& body, const std::string& stationID, double& lat, double& lon,
                          std::string& error) {
  JsonDocument filter;
  filter["stations"][0]["lat"] = true;
  filter["stations"][0]["lng"] = true;
  JsonDocument doc(jsonAllocator());
  const bool parsed = !deserializeJson(doc, body, DeserializationOption::Filter(filter));
  JsonObject station = doc["stations"][0];
  if (!parsed || !station["lat"].is<double>() || !station["lng"].is<double>()) {
    error = "NOAA: no location for station " + stationID;
    return false;
  }
  lat = station["lat"].as<double>();
  lon = station["lng"].as<double>();
  return true;
}

bool parseOffsets(const std::string& body, const std::string& stationID, bool& subordinate, Offsets& out,
                  std::string& error) {
  JsonDocument doc(jsonAllocator());
  if (deserializeJson(doc, body)) {
    error = "NOAA: unreadable tide-prediction offsets for station " + stationID;
    return false;
  }
  subordinate = false;
  if (std::string(doc["type"] | "") != "S") return true;
  subordinate = true;
  const std::string kind = doc["heightAdjustedType"] | "";
  const std::string reference = doc["refStationId"] | "";
  if (kind == "A") {
    error = "Station " + stationID + " is a subordinate station whose heights are corrected by adding a fixed amount to reference station " +
            reference + "'s (\"A\" offsets). Only stations corrected by a ratio (\"R\" offsets) are supported; see the README's Limitations.";
    return false;
  }
  const char* keys[] = {"timeOffsetHighTide", "timeOffsetLowTide", "heightOffsetHighTide", "heightOffsetLowTide"};
  bool numbers = true;
  for (const char* key : keys) numbers = numbers && (doc[key].is<double>() || doc[key].is<long>());
  if (kind != "R" || reference.empty() || !numbers) {
    error = "NOAA: incomplete tide-prediction offsets for subordinate station " + stationID;
    return false;
  }
  out.referenceID = reference;
  out.timeHigh = doc["timeOffsetHighTide"].as<double>();
  out.timeLow = doc["timeOffsetLowTide"].as<double>();
  out.ratioHigh = doc["heightOffsetHighTide"].as<double>();
  out.ratioLow = doc["heightOffsetLowTide"].as<double>();
  return true;
}

}  // namespace tide
