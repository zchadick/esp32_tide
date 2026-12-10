#include "shellfish.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cctype>
#include <cmath>

#include "json_memory.h"

namespace tide {

namespace {

const char* const DOH_SERVICES = "https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/";

std::string trim(const std::string& s) {
  const size_t first = s.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return "";
  return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool validZoneID(const std::string& id) {
  return !id.empty() && id.find_first_not_of("0123456789.") == std::string::npos;
}

// The shared part of the parsers: JSON, no ArcGIS error, a features array
bool readFeatures(const std::string& body, const JsonDocument& filter, JsonDocument& doc, const char* what,
                  std::string& error) {
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) || doc.isNull()) {
    error = std::string("DOH: ") + what + " isn't JSON";
    return false;
  }
  if (!doc["error"].isNull()) {
    const char* message = doc["error"]["message"];
    error = std::string("DOH: ") + what + ": " + (message ? message : "error");
    return false;
  }
  if (!doc["features"].is<JsonArrayConst>()) {
    error = std::string("DOH: ") + what + " has no features";
    return false;
  }
  return true;
}

// Species DOH names in partial closures that aren't oysters. Anything else in a list is unclear.
const char* const NOT_OYSTERS[] = {"butter clams", "varnish clams", "geoducks", "geoduck", "razor clams", "scallops"};

Verdict worse(Verdict a, Verdict b) { return static_cast<int>(a) > static_cast<int>(b) ? a : b; }

// Meters from a point to a segment, on a flat local projection (fine at these distances)
double segmentMeters(const LonLat& p, const LonLat& a, const LonLat& b, double cosLat) {
  constexpr double M_PER_DEG = 111195;
  const double ax = (a.lon - p.lon) * cosLat, ay = a.lat - p.lat;
  const double bx = (b.lon - p.lon) * cosLat, by = b.lat - p.lat;
  const double dx = bx - ax, dy = by - ay;
  const double len = dx * dx + dy * dy;
  const double t = len == 0 ? 0 : std::max(0.0, std::min(1.0, -(ax * dx + ay * dy) / len));
  return std::hypot(ax + t * dx, ay + t * dy) * M_PER_DEG;
}

}  // namespace

const char* const DOH_POLLUTED_URL =
    "https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/Shellfish_Polluted_Areas_view/FeatureServer/0/"
    "query?where=1%3D1&outFields=OBJECTID&outSR=4326&geometryPrecision=5&f=json";
// Simplified to about 20 m (maxAllowableOffset) and 4 decimals (about 10 m): 127 KB instead of 266 KB,
// and the same answer for every DOH beach with the 100 m tolerance (checked Dec 2026)
const char* const DOH_VIBRIO_URL =
    "https://services8.arcgis.com/rGGrs6HCnw87OFOT/ArcGIS/rest/services/Vibrio_High_Risk_Area_for_SSmap/FeatureServer/0/"
    "query?where=1%3D1&outFields=OBJECTID&outSR=4326&geometryPrecision=4&maxAllowableOffset=0.0002&f=json";

std::string dohZonesUrl(const std::vector<std::string>& zoneIDs) {
  std::string in;
  for (const std::string& id : zoneIDs) in += (in.empty() ? "" : "%2C") + std::string("%27") + id + "%27";
  return std::string(DOH_SERVICES) + "Biotoxin_Closure_Zones/FeatureServer/0/query?where=ZONEID%20IN%20(" + in +
         ")&outFields=ZONEID,SPECIEDESCRIPTION&returnGeometry=false&f=json";
}

std::string dohBeachUrl(int beachID) {
  return std::string(DOH_SERVICES) + "Recreational_Shellfish_Beaches/FeatureServer/0/query?where=BEACHID%3D" +
         std::to_string(beachID) + "&outFields=BEACHID,CLASSIFICATION,Midx,Midy&returnGeometry=false&f=json";
}

bool parseZoneList(const std::string& text, std::vector<std::string>& out, std::string& error) {
  out.clear();
  size_t pos = 0;
  for (;;) {
    const size_t comma = text.find(',', pos);
    const std::string id = trim(text.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
    if (!validZoneID(id)) {
      error = "zone IDs must be DOH ZONEIDs (digits and dots), separated by commas, e.g. \"91.01\" or \"91.01,81.01\"";
      return false;
    }
    out.push_back(id);
    if (comma == std::string::npos) return true;
    pos = comma + 1;
  }
}

bool parseDohZones(const std::string& body, std::vector<ShellfishZone>& out, std::string& error) {
  JsonDocument filter;
  filter["error"] = true;
  filter["features"][0]["attributes"]["ZONEID"] = true;
  filter["features"][0]["attributes"]["SPECIEDESCRIPTION"] = true;
  JsonDocument doc(jsonAllocator());
  if (!readFeatures(body, filter, doc, "biotoxin zones", error)) return false;
  out.clear();
  for (JsonObjectConst feature : doc["features"].as<JsonArrayConst>()) {
    const char* id = feature["attributes"]["ZONEID"];
    const char* species = feature["attributes"]["SPECIEDESCRIPTION"];
    if (!id) continue;
    out.push_back(ShellfishZone{trim(id), species ? trim(species) : ""});
  }
  return true;
}

bool parseDohBeach(const std::string& body, ShellfishBeach& out, std::string& error) {
  JsonDocument filter;
  filter["error"] = true;
  filter["features"][0]["attributes"]["CLASSIFICATION"] = true;
  filter["features"][0]["attributes"]["Midx"] = true;
  filter["features"][0]["attributes"]["Midy"] = true;
  JsonDocument doc(jsonAllocator());
  if (!readFeatures(body, filter, doc, "beach", error)) return false;
  out = ShellfishBeach{};
  JsonArrayConst features = doc["features"];
  if (features.size() == 0) return true;
  JsonObjectConst a = features[0]["attributes"];
  out.found = true;
  const char* classification = a["CLASSIFICATION"];
  out.classification = classification ? trim(classification) : "";
  if (a["Midx"].is<double>() && a["Midy"].is<double>()) {
    out.lon = a["Midx"].as<double>();
    out.lat = a["Midy"].as<double>();
    out.hasPosition = out.lon >= -180 && out.lon <= 180 && out.lat >= -90 && out.lat <= 90;
  }
  return true;
}

bool parseDohPolygons(const std::string& body, std::vector<Polygon>& out, std::string& error) {
  JsonDocument filter;
  filter["error"] = true;
  filter["exceededTransferLimit"] = true;
  filter["features"][0]["geometry"]["rings"] = true;
  JsonDocument doc(jsonAllocator());
  if (!readFeatures(body, filter, doc, "areas", error)) return false;
  if (doc["exceededTransferLimit"] | false) {
    error = "DOH: areas: more than one page of results";
    return false;
  }
  out.clear();
  // Iterators throughout: ArduinoJson's arrays are linked lists (see CLAUDE.md, Gotchas)
  for (JsonObjectConst feature : doc["features"].as<JsonArrayConst>()) {
    Polygon polygon;
    for (JsonArrayConst ring : feature["geometry"]["rings"].as<JsonArrayConst>()) {
      Ring r;
      for (JsonArrayConst point : ring) {
        auto it = point.begin();
        if (it == point.end() || !it->is<double>()) continue;
        LonLat p;
        p.lon = it->as<double>();
        ++it;
        if (it == point.end() || !it->is<double>()) continue;
        p.lat = it->as<double>();
        r.push_back(p);
      }
      if (r.size() >= 3) polygon.push_back(std::move(r));
    }
    if (!polygon.empty()) out.push_back(std::move(polygon));
  }
  return true;
}

Where locate(const std::vector<Polygon>& polygons, double lon, double lat, double nearM) {
  const LonLat p{lon, lat};
  const double cosLat = std::cos(lat * 3.14159265358979323846 / 180);
  Where where = Where::Outside;
  for (const Polygon& polygon : polygons) {
    bool inside = false;
    for (const Ring& ring : polygon) {
      if (ring.size() < 2) continue;
      for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const LonLat& a = ring[i];
        const LonLat& b = ring[j];
        if ((a.lat > lat) != (b.lat > lat) && lon < (b.lon - a.lon) * (lat - a.lat) / (b.lat - a.lat) + a.lon) {
          inside = !inside;
        }
        if (where == Where::Outside && segmentMeters(p, a, b, cosLat) <= nearM) where = Where::Near;
      }
    }
    if (inside) return Where::Inside;
  }
  return where;
}

Verdict oysterBiotoxin(const std::string& species) {
  const std::string s = lower(trim(species));
  if (s == "none") return Verdict::Clear;
  if (s == "all species") return Verdict::Closed;
  const std::string allBut = "all species excluding ";
  if (s.compare(0, allBut.size(), allBut) == 0) {
    return s.find("oyster") == std::string::npos ? Verdict::Closed : Verdict::Unclear;
  }
  if (s.empty()) return Verdict::Unclear;
  // A list of species: "Butter Clams,Varnish Clams" (or "… and …")
  std::vector<std::string> items;
  std::string list = s;
  for (size_t at; (at = list.find(" and ")) != std::string::npos;) list.replace(at, 5, ",");
  size_t pos = 0;
  for (;;) {
    const size_t comma = list.find(',', pos);
    items.push_back(trim(list.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos)));
    if (comma == std::string::npos) break;
    pos = comma + 1;
  }
  Verdict v = Verdict::Clear;
  for (const std::string& item : items) {
    if (item.find("oyster") != std::string::npos) return Verdict::Closed;
    const bool known = std::any_of(std::begin(NOT_OYSTERS), std::end(NOT_OYSTERS),
                                   [&](const char* name) { return item == name; });
    if (!known) v = Verdict::Unclear;
  }
  return v;
}

Verdict oysterClassification(const std::string& classification) {
  const std::string c = lower(trim(classification));
  if (c == "open") return Verdict::Clear;
  if (c == "closed") return Verdict::Closed;
  return Verdict::Unclear;  // Conditionally Open, Unclassified, or anything new
}

bool inVibrioArea(const ShellfishBeach& beach, const std::vector<Polygon>& vibrio) {
  return beach.hasPosition && locate(vibrio, beach.lon, beach.lat) != Where::Outside;
}

OysterStatus assessOysters(const std::vector<std::string>& zoneIDs, const std::vector<ShellfishZone>& zones,
                           const ShellfishBeach& beach, const std::vector<Polygon>& polluted, bool vibrioArea,
                           int64_t fetchedAt) {
  OysterStatus s;
  s.known = true;
  s.fetchedAt = fetchedAt;
  s.vibrioArea = vibrioArea;
  for (const std::string& id : zoneIDs) {
    auto zone = std::find_if(zones.begin(), zones.end(), [&](const ShellfishZone& z) { return z.id == id; });
    s.biotoxin = worse(s.biotoxin, zone == zones.end() ? Verdict::Unclear : oysterBiotoxin(zone->species));
  }
  if (!beach.found) {
    s.pollution = Verdict::Unclear;
    return s;
  }
  s.pollution = oysterClassification(beach.classification);
  if (!beach.hasPosition) {
    s.pollution = worse(s.pollution, Verdict::Unclear);
    return s;
  }
  const Where inPolluted = locate(polluted, beach.lon, beach.lat);
  s.pollution = worse(s.pollution, inPolluted == Where::Inside ? Verdict::Closed
                                   : inPolluted == Where::Near ? Verdict::Unclear
                                                               : Verdict::Clear);
  return s;
}

bool vibrioSeason(int64_t now, const TimeZone& zone) {
  const int month = zone.localParts(now).month;
  return month >= 5 && month <= 9;
}

std::vector<TextPart> oysterMessage(const OysterStatus& status, int64_t now, const TimeZone& zone) {
  if (!status.known || now - status.fetchedAt > SHELLFISH_EXPIRY_MS) {
    return {{"Oyster Status Unknown", TextColor::Gray}};
  }
  auto reasons = [&](Verdict v) {
    std::string out;
    if (status.biotoxin == v) out = "biotoxin";
    if (status.pollution == v) out += (out.empty() ? "" : ", ") + std::string("pollution");
    return out;
  };
  const std::string closed = reasons(Verdict::Closed);
  if (!closed.empty()) return {{"Oysters Closed (" + closed + ")", TextColor::Red}};
  const std::string unclear = reasons(Verdict::Unclear);
  if (!unclear.empty()) return {{"Oysters: Check DOH (" + unclear + ")", TextColor::Yellow}};
  std::vector<TextPart> parts{{"No Oyster Warnings", TextColor::Green}};
  if (status.vibrioArea && vibrioSeason(now, zone)) {
    parts.push_back({" \xC2\xB7 ", TextColor::Gray});
    parts.push_back({"Vibrio season", TextColor::Yellow});
  }
  return parts;
}

std::string describeOysters(const OysterStatus& status) {
  auto verdictWord = [](Verdict v) { return v == Verdict::Closed ? "closed" : v == Verdict::Unclear ? "unclear" : "clear"; };
  return std::string("biotoxin ") + verdictWord(status.biotoxin) + ", pollution " + verdictWord(status.pollution) +
         (status.vibrioArea ? ", Vibrio area" : "");
}

}  // namespace tide
