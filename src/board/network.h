// Wi-Fi, the clock (SNTP) and HTTPS GET for the tide logic.
#pragma once

#include <string>
#include <vector>

#include "platform.h"
#include "wifi_problem.h"

namespace board {

// Set up Wi-Fi with the networks in config.local.h (CONFIG_WIFI_NETWORKS). Doesn't connect yet.
void wifiStart();
// The outcome of wifiKeepConnected(). `problem` is the strongest network's (or NoKnownNetwork);
// `detail` is for the serial log only (network names and reasons). `seen` is every network the scan
// found (2.4 GHz only), when it scanned. `failures` has each saved network in range that failed to join.
struct WifiAttempt {
    tide::WifiProblem problem = tide::WifiProblem::None;
    std::string detail;
    std::vector<tide::SeenNetwork> seen;
    std::vector<tide::JoinFailure> failures;
};

// If not connected: scan, then try the configured networks in range, strongest first. Blocks for
// a few seconds, plus up to 10 s per network tried; call it from the network task, repeatedly,
// until connected and again after a drop. Returns None once connected.
WifiAttempt wifiKeepConnected();
bool wifiConnected();
// The name of the network joined
std::string wifiNetworkName();
// The names of the networks in config.local.h
std::vector<std::string> wifiSavedNames();
// The board's Wi-Fi (station) MAC address
void wifiMacAddress(uint8_t mac[6]);

// Start syncing the clock over SNTP (call once Wi-Fi is up). The clock is UTC; tide_core converts
// to local time itself (CONFIG_TIMEZONE), so no time zone is set on the device.
void timeStart();
bool timeValid();

// Current time as UTC milliseconds
int64_t nowMs();

// HTTPS GET and POST (a form). Each host is checked against its own root certificate only: NOAA's
// (include/noaa_root_ca.h, also DOH's services8.arcgis.com for the oyster warning) and ETSS's
// (include/etss_root_ca.h). Logs only short descriptions, not URLs.
tide::HttpGet httpsGet(tide::Logger log);
tide::HttpPost httpsPost(tide::Logger log);

}  // namespace board
