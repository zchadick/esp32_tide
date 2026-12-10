// The oyster warning: is it safe to harvest oysters at one beach, from the Washington State
// Department of Health's (DOH) shellfish data? Not part of MMM-TideChartSVG.
//
// DOH publishes the data behind its Shellfish Safety Map as public ArcGIS feature services
// (services8.arcgis.com, no key). The board asks for four things, none of which says where it is
// (the first three on every fetch, the last only until it has worked once, normally at boot):
//  - the configured biotoxin closure zones, by ZONEID (Biotoxin_Closure_Zones): which species each
//    zone is closed for (PSP, ASP and DSP biotoxins). DOH updates it when closures change.
//  - the configured beach, by BEACHID (Recreational_Shellfish_Beaches): its pollution classification
//    (Open, Closed, Conditionally Open, Unclassified) and its position. Only the classification is
//    used from this layer: its biotoxin and season fields were found out of date (Dec 2026).
//  - every temporary polluted area (Shellfish_Polluted_Areas_view, about 12 polygons, ~19 KB):
//    sewage spills and the like, checked against the beach's position here.
//  - every Vibrio advisory area (Vibrio_High_Risk_Area_for_SSmap, 28 polygons, simplified to
//    ~127 KB): the summer Vibrio advisory, checked against the beach's position here. Only the
//    answer (in an area or not) is kept, until the next restart: the areas rarely change (last
//    edited 2025) and the board restarts daily, so the big download happens once a day, not every
//    6 hours (the user's choice, Dec 2026).
//
// The rules, for oysters only, decided with the user:
//  - Red "Oysters Closed (biotoxin, pollution)" only when the data clearly closes oysters: a zone
//    closed for "All Species" (or "All Species excluding Razor Clams"), a beach classified Closed,
//    or a beach inside a polluted area. Red wins over everything else.
//  - Yellow "Oysters: Check DOH (biotoxin, pollution)" when the board has data but it isn't a clear
//    closed or a clear no-warning: a species list or classification it doesn't recognize, a
//    Conditionally Open or Unclassified beach, a configured zone DOH didn't return, a beach DOH
//    didn't return, or a beach within 100 m of a polluted area's edge (but not inside).
//  - Green "No Oyster Warnings" otherwise. From May through September, at a beach in (or within
//    100 m of) a Vibrio advisory area, it adds a gray " · " and a yellow "Vibrio season".
//  - Gray "Oyster Status Unknown" when the board has no data: nothing fetched yet, or the last
//    successful fetch is more than 24 hours old (a failed fetch keeps the last result until then).
// The 100 m tolerance: beaches are points on the shoreline, and the Vibrio polygons follow the
// shoreline, so about half the beaches next to one sit just outside it (most within 50 m).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tide_time.h"

namespace tide {

constexpr int64_t SHELLFISH_INTERVAL_MS = 6 * HOUR_MS;  // with ETSS's cycle; DOH changes zones at most daily
constexpr int64_t SHELLFISH_EXPIRY_MS = DAY_MS;         // after this, a result is too old to show
constexpr double SHELLFISH_NEAR_M = 100;                // "near" a polygon: within this many meters of its edge

// The requests (GET). Zone IDs are DOH's ZONEIDs ("91.01"); only digits and dots are allowed.
std::string dohZonesUrl(const std::vector<std::string>& zoneIDs);
std::string dohBeachUrl(int beachID);
extern const char* const DOH_POLLUTED_URL;
extern const char* const DOH_VIBRIO_URL;

// A zone ID setting ("91.01,81.01") → IDs. False (with a message) if empty or not digits and dots.
bool parseZoneList(const std::string& text, std::vector<std::string>& out, std::string& error);

struct ShellfishZone {
  std::string id;
  std::string species;  // SPECIEDESCRIPTION: "None", "All Species", "Butter Clams,Varnish Clams", …
};

struct ShellfishBeach {
  bool found = false;          // DOH returned the beach
  std::string classification;  // "Open", "Closed", "Conditionally Open", "Unclassified"
  bool hasPosition = false;
  double lon = 0, lat = 0;     // the beach's midpoint (WGS 84)
};

struct LonLat {
  double lon = 0, lat = 0;
};
using Ring = std::vector<LonLat>;
using Polygon = std::vector<Ring>;  // outer rings and holes, as ArcGIS sends them (even-odd rule)

// Parsers. False (with a message) for anything that isn't a feature query's answer, including
// ArcGIS's own errors (HTTP 200 with {"error": …}). An empty answer is not an error.
bool parseDohZones(const std::string& body, std::vector<ShellfishZone>& out, std::string& error);
bool parseDohBeach(const std::string& body, ShellfishBeach& out, std::string& error);
bool parseDohPolygons(const std::string& body, std::vector<Polygon>& out, std::string& error);

enum class Where { Outside, Near, Inside };
// Where a point is: inside a polygon, within `nearM` meters of one's edge, or outside them all
Where locate(const std::vector<Polygon>& polygons, double lon, double lat, double nearM = SHELLFISH_NEAR_M);

enum class Verdict { Clear, Unclear, Closed };
// One zone's species list, for oysters
Verdict oysterBiotoxin(const std::string& species);
// A beach's classification, for oysters (pollution closures cover all shellfish)
Verdict oysterClassification(const std::string& classification);

// The outcome of one successful fetch
struct OysterStatus {
  bool known = false;      // fetched at least once
  int64_t fetchedAt = 0;   // UTC ms
  Verdict biotoxin = Verdict::Clear;
  Verdict pollution = Verdict::Clear;
  bool vibrioArea = false;  // the beach is in (or near) a Vibrio advisory area
};

// Whether the beach is in (or within 100 m of) a Vibrio advisory area. False without a position.
bool inVibrioArea(const ShellfishBeach& beach, const std::vector<Polygon>& vibrio);

// Put the answers together. `zoneIDs` are the zones asked for: one DOH didn't return is Unclear.
// `vibrioArea` is inVibrioArea's answer, kept from the first fetch.
OysterStatus assessOysters(const std::vector<std::string>& zoneIDs, const std::vector<ShellfishZone>& zones,
                           const ShellfishBeach& beach, const std::vector<Polygon>& polluted, bool vibrioArea,
                           int64_t fetchedAt);

// The header's text, as colored parts
enum class TextColor { Red, Green, Yellow, Gray };
struct TextPart {
  std::string text;
  TextColor color;
};
std::vector<TextPart> oysterMessage(const OysterStatus& status, int64_t now, const TimeZone& zone);
// Vibrio season: May through September, local time
bool vibrioSeason(int64_t now, const TimeZone& zone);
// The log's one-line summary: "biotoxin closed, pollution clear, Vibrio area"
std::string describeOysters(const OysterStatus& status);

}  // namespace tide
