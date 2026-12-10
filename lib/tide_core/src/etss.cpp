#include "etss.h"

#include <ArduinoJson.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "json_memory.h"

namespace tide {

const char* const ETSS_STATION_LIST_URL = "https://slosh.nws.noaa.gov/etsurge2.0/datafiles/master.csv";
const char* const ETSS_DATA_URL = "https://slosh.nws.noaa.gov/etsurge2.0/fixed/php/getData.php";

namespace {

constexpr double MISSING = 9999;

std::string trim(const std::string& s) {
  const size_t first = s.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return "";
  return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> out;
  size_t pos = 0;
  for (;;) {
    const size_t comma = line.find(',', pos);
    out.push_back(line.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
    if (comma == std::string::npos) return out;
    pos = comma + 1;
  }
}

}  // namespace

bool parseEtssStationList(const std::string& text, std::vector<EtssStation>& out, std::string& error) {
  std::vector<std::string> lines;
  size_t pos = 0;
  const std::string body = trim(text);
  while (pos <= body.size()) {
    size_t end = body.find('\n', pos);
    if (end == std::string::npos) end = body.size();
    const std::string line = trim(body.substr(pos, end - pos));
    if (!line.empty()) lines.push_back(line);
    pos = end + 1;
  }
  if (lines.empty()) {
    error = "ETSS: empty station list";
    return false;
  }
  std::vector<std::string> header = split(lines[0]);
  for (std::string& h : header) h = trim(h);
  const char* names[] = {"Station Name", "Station ID", "Station Lat", "Station Lon", "Obs?", "Tide?"};
  size_t col[6];
  for (int i = 0; i < 6; i++) {
    size_t c = 0;
    while (c < header.size() && header[c] != names[i]) c++;
    if (c == header.size()) {
      error = std::string("ETSS: station list has no \"") + names[i] + "\" column";
      return false;
    }
    col[i] = c;
  }
  out.clear();
  for (size_t l = 1; l < lines.size(); l++) {
    const std::vector<std::string> f = split(lines[l]);
    for (size_t c : col) {
      if (c >= f.size()) {
        error = "ETSS: unreadable station list row " + std::to_string(l + 1);
        return false;
      }
    }
    EtssStation s;
    s.name = trim(f[col[0]]);
    s.id = trim(f[col[1]]);
    s.lat = std::strtod(f[col[2]].c_str(), nullptr);
    s.lon = std::strtod(f[col[3]].c_str(), nullptr);
    s.obs = trim(f[col[4]]) == "1";
    s.tide = trim(f[col[5]]) == "1";
    out.push_back(s);
  }
  return true;
}

double distanceKm(double lat1, double lon1, double lat2, double lon2) {
  const double r = M_PI / 180;
  const double a = std::pow(std::sin((lat2 - lat1) * r / 2), 2) +
                   std::cos(lat1 * r) * std::cos(lat2 * r) * std::pow(std::sin((lon2 - lon1) * r / 2), 2);
  return 2 * 6371 * std::asin(std::sqrt(a));
}

bool nearestEtssStation(const std::vector<EtssStation>& stations, double lat, double lon, EtssChoice& out,
                        std::string& error) {
  bool found = false;
  for (const EtssStation& s : stations) {
    if (!s.obs || !s.tide) continue;
    const double km = distanceKm(lat, lon, s.lat, s.lon);
    if (!found || km < out.km) {
      out = EtssChoice{s.id, s.name, km};
      found = true;
    }
  }
  if (!found) error = "ETSS: no station with observations and tides in the station list";
  return found;
}

bool parseEtssTime(const std::string& text, int64_t& out) {
  if (text.size() != 12) return false;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
  }
  auto num = [&](size_t at, size_t len) { return std::atoi(text.substr(at, len).c_str()); };
  out = utcMs(num(0, 4), num(4, 2), num(6, 2), num(8, 2), num(10, 2));
  return true;
}

std::string etssDataForm(const std::string& etssID) {
  std::string out = "st=";
  for (char c : etssID) {
    if (std::isalnum(static_cast<unsigned char>(c))) {
      out += c;
    } else {
      char hex[4];
      snprintf(hex, sizeof hex, "%%%02X", static_cast<unsigned char>(c));
      out += hex;
    }
  }
  return out;
}

bool parseEtssOffsets(const std::string& body, const std::string& etssID, EtssOffsets& out, std::string& error) {
  JsonDocument filter;
  filter["ts"] = true;
  filter["pred"] = true;
  filter["twl"] = true;
  JsonDocument doc(jsonAllocator());
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) || doc.isNull()) {
    error = "ETSS: station data isn't JSON";
    return false;
  }
  out.clear();
  JsonArray ts = doc["ts"], twl = doc["twl"], pred = doc["pred"];
  if (!ts.isNull() && !twl.isNull() && !pred.isNull()) {
    // The three arrays walked together: ArduinoJson's arrays are linked lists, so indexing each
    // element would take seconds on the board (about 2200 hours of data).
    auto total = twl.begin(), tide = pred.begin();
    for (auto time = ts.begin(); time != ts.end() && total != twl.end() && tide != pred.end(); ++time, ++total, ++tide) {
      if (!total->is<double>() || !tide->is<double>()) continue;
      const double t = total->as<double>(), p = tide->as<double>();
      if (t == MISSING || p == MISSING) continue;
      const char* text = time->as<const char*>();
      int64_t when;
      if (!parseEtssTime(text ? text : "", when)) {
        error = std::string("ETSS: unexpected time ") + (text ? text : "");
        return false;
      }
      out.push_back(EtssOffset{when, t - p});
    }
  }
  if (out.empty()) {
    error = "ETSS: no forecast for station " + etssID;
    return false;
  }
  return true;
}

Points adjustCurve(const Points& curve, const EtssOffsets& offsets, double scale) {
  Points out;
  if (offsets.empty()) return out;
  size_t k = 0;
  for (const Point& p : curve) {
    if (p.t < offsets.front().t || p.t > offsets.back().t) continue;
    while (k + 1 < offsets.size() && offsets[k + 1].t < p.t) k++;
    const EtssOffset& a = offsets[k];
    const EtssOffset& b = k + 1 < offsets.size() ? offsets[k + 1] : a;
    const double off = b.t == a.t ? a.off
                                  : a.off + (b.off - a.off) * static_cast<double>(p.t - a.t) / static_cast<double>(b.t - a.t);
    Point q;
    q.t = p.t;
    q.v = p.v + off * scale;
    out.push_back(q);
  }
  return out;
}

}  // namespace tide
