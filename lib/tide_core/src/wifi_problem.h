// Why the board couldn't join Wi-Fi, from the reason code the access point (or the Wi-Fi driver)
// gave, and the text shown on screen for it. The board's network code supplies the codes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tide {

enum class WifiProblem {
  None,              // connected
  NoKnownNetwork,    // no saved network is in range
  PasswordRejected,  // a configured network is in range, but the password failed
  Refused,           // a configured network is in range, but it turned the board away for another reason
  NoAnswer,          // a configured network is in range, but joining it timed out (no reason given)
};

// ESP-IDF's wifi_err_reason_t values used below (802.11 reason codes, plus ESP-IDF's own from 200)
constexpr uint8_t WIFI_REASON_CODE_MIC_FAILURE = 14;
constexpr uint8_t WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT = 15;
constexpr uint8_t WIFI_REASON_CODE_NO_AP_FOUND = 201;
constexpr uint8_t WIFI_REASON_CODE_AUTH_FAIL = 202;
constexpr uint8_t WIFI_REASON_CODE_HANDSHAKE_TIMEOUT = 204;

// The problem for a failed join, from the last disconnect reason seen during it (0: none seen)
WifiProblem classifyWifiFailure(uint8_t disconnectReason);

// A few words for the serial log
std::string wifiProblemLogText(WifiProblem problem);

// A network found by a Wi-Fi scan. The board's radio is 2.4 GHz only, so 5 GHz networks never
// appear. A hidden network has an empty name.
struct SeenNetwork {
  std::string name;
  int rssi = 0;  // signal strength, dBm
};

// A saved network that was in range but couldn't be joined
struct JoinFailure {
  std::string name;
  WifiProblem problem = WifiProblem::NoAnswer;
};

// The text below "Connecting to Wi-Fi…" when no saved network is in range: says so, names the saved
// networks, then lists what the scan did find (seenNetworksScreenText). Plain ASCII (the fonts have
// ASCII and the ellipsis only); names are in quotes, as in seenNetworksScreenText.
std::string noSavedNetworkScreenText(const std::vector<std::string>& saved, const std::vector<SeenNetwork>& seen,
                                     size_t maxShown = 10);

// The text when saved networks were in range but none could be joined: one paragraph per network
// (strongest first, at most `maxShown`, then how many more), naming it, with what to do about it
std::string joinFailuresScreenText(const std::vector<JoinFailure>& failures, size_t maxShown = 3);

// The text when the board joined `network` but nothing gets through to the internet (no time from
// the time servers, or no response from NOAA). Usually a guest network's sign-in page.
std::string noInternetScreenText(const std::string& network);

// "Wi-Fi MAC address: 02:00:5E:AB:CD:0F", for the screen's bottom right while Wi-Fi has a problem
// (a network's owner may need it to let the board in)
std::string macAddressScreenText(const uint8_t mac[6]);

// For the screen when no saved network is in range: the networks the scan did find, so a
// misspelled name, a hidden network or a 5 GHz-only network can be told apart. Strongest first,
// each name once and in quotes (so stray spaces show), at most `maxShown`, then how many more and
// how many hidden. Bytes outside printable ASCII become '?' (the fonts have ASCII only).
std::string seenNetworksScreenText(const std::vector<SeenNetwork>& seen, size_t maxShown = 10);

// The same for the serial log: every network, with its signal strength
std::string seenNetworksLogText(const std::vector<SeenNetwork>& seen);

}  // namespace tide
