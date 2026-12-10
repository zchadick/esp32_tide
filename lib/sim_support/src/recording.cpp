#include "recording.h"

namespace sim {

std::string queryParam(const std::string& url, const std::string& name) {
  const size_t q = url.find('?');
  if (q == std::string::npos) return "";
  size_t pos = q + 1;
  while (pos < url.size()) {
    size_t end = url.find('&', pos);
    if (end == std::string::npos) end = url.size();
    const std::string pair = url.substr(pos, end - pos);
    const size_t eq = pair.find('=');
    if (eq != std::string::npos && pair.substr(0, eq) == name) return pair.substr(eq + 1);
    pos = end + 1;
  }
  return "";
}

namespace {

bool endsWith(const std::string& text, const std::string& end) {
  return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

}  // namespace

std::string recordingName(const std::string& url, const std::string& form) {
  if (endsWith(url, "/etsurge2.0/datafiles/master.csv")) return "etss-master.csv";
  if (endsWith(url, "/etsurge2.0/fixed/php/getData.php")) {
    const std::string station = queryParam("?" + form, "st");
    return station.empty() ? "" : "etss-" + station + ".json";
  }
  if (url.find("://services8.arcgis.com/") != std::string::npos) {
    if (url.find("/Biotoxin_Closure_Zones/") != std::string::npos) return "doh-zones.json";
    if (url.find("/Shellfish_Polluted_Areas_view/") != std::string::npos) return "doh-polluted.json";
    if (url.find("/Vibrio_High_Risk_Area_for_SSmap/") != std::string::npos) return "doh-vibrio.json";
    if (url.find("/Recreational_Shellfish_Beaches/") != std::string::npos) {
      const std::string where = queryParam(url, "where");
      const std::string prefix = "BEACHID%3D";
      if (where.compare(0, prefix.size(), prefix) == 0) return "doh-beach-" + where.substr(prefix.size()) + ".json";
    }
    return "";
  }
  const std::string meta = "/mdapi/prod/webapi/stations/";
  const size_t m = url.find(meta);
  if (m != std::string::npos) {
    std::string rest = url.substr(m + meta.size());
    const size_t slash = rest.find('/');
    if (slash != std::string::npos && rest.substr(slash) == "/tidepredoffsets.json") return "offsets-" + rest.substr(0, slash) + ".json";
    const size_t dot = rest.find(".json");
    if (dot != std::string::npos && slash == std::string::npos) return "station-" + rest.substr(0, dot) + ".json";
    return "";
  }
  if (url.find("/api/prod/datagetter?") == std::string::npos) return "";
  const std::string station = queryParam(url, "station");
  if (station.empty()) return "";
  const char* kind = queryParam(url, "product") == "water_level" ? "obs" : queryParam(url, "interval") == "hilo" ? "hilo" : "curve";
  return std::string(kind) + "-" + station + ".json";
}

}  // namespace sim
