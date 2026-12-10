#include "wifi_problem.h"

#include <algorithm>

namespace tide {

namespace {

// Named networks, each name once at its strongest, strongest first; hidden ones only counted
std::vector<SeenNetwork> namedByStrength(const std::vector<SeenNetwork>& seen, size_t& hidden) {
  hidden = 0;
  std::vector<SeenNetwork> named;
  for (const SeenNetwork& network : seen) {
    if (network.name.empty()) {
      hidden++;
      continue;
    }
    auto same = std::find_if(named.begin(), named.end(),
                             [&](const SeenNetwork& n) { return n.name == network.name; });
    if (same == named.end()) {
      named.push_back(network);
    } else if (network.rssi > same->rssi) {
      same->rssi = network.rssi;
    }
  }
  std::stable_sort(named.begin(), named.end(),
                   [](const SeenNetwork& a, const SeenNetwork& b) { return a.rssi > b.rssi; });
  return named;
}

std::string quoted(const std::string& name) {
  std::string out = "\"";
  for (unsigned char c : name) out += (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?';
  return out + "\"";
}

std::string hiddenText(size_t hidden) {
  return std::to_string(hidden) + (hidden == 1 ? " hidden network" : " hidden networks");
}

}  // namespace

WifiProblem classifyWifiFailure(uint8_t disconnectReason) {
  switch (disconnectReason) {
    case 0:
      return WifiProblem::NoAnswer;
    case WIFI_REASON_CODE_NO_AP_FOUND:
      return WifiProblem::NoKnownNetwork;  // it went out of range between the scan and the join
    case WIFI_REASON_CODE_AUTH_FAIL:
    case WIFI_REASON_CODE_4WAY_HANDSHAKE_TIMEOUT:  // how WPA2 usually reports a wrong password
    case WIFI_REASON_CODE_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_CODE_MIC_FAILURE:
      return WifiProblem::PasswordRejected;
    default:
      return WifiProblem::Refused;
  }
}

const char* const kTryingAgain = "Trying again\xE2\x80\xA6";

std::string noSavedNetworkScreenText(const std::vector<std::string>& saved, const std::vector<SeenNetwork>& seen,
                                     size_t maxShown) {
  std::string text = std::string("No saved Wi-Fi network in range. ") + kTryingAgain + "\n\nSaved networks: ";
  for (size_t i = 0; i < saved.size(); i++) text += (i ? ", " : "") + quoted(saved[i]);
  return text + ".\n\n" + seenNetworksScreenText(seen, maxShown);
}

std::string joinFailuresScreenText(const std::vector<JoinFailure>& failures, size_t maxShown) {
  std::string text;
  for (size_t i = 0; i < failures.size() && i < maxShown; i++) {
    const JoinFailure& f = failures[i];
    if (!text.empty()) text += "\n\n";
    text += "Couldn't join " + quoted(f.name) + ": ";
    switch (f.problem) {
      case WifiProblem::PasswordRejected:
        text += "it rejected the password. Check this network's password in config.local.h.";
        break;
      case WifiProblem::Refused:
        text += "it refused the connection. It may be full, or let in only devices it knows (see the MAC "
                "address below).";
        break;
      case WifiProblem::NoAnswer:
        text += "it didn't answer within 10 seconds. The signal may be too weak; try moving the board "
                "closer to the router.";
        break;
      case WifiProblem::NoKnownNetwork:
        text += "it went out of range while joining.";
        break;
      case WifiProblem::None:
        text += "unknown problem.";
        break;
    }
  }
  if (failures.size() > maxShown) {
    const size_t more = failures.size() - maxShown;
    text += "\n\nAnd " + std::to_string(more) + (more == 1 ? " more saved network" : " more saved networks") +
            " couldn't be joined (see the serial log).";
  }
  return text + (text.empty() ? "" : "\n\n") + kTryingAgain;
}

std::string noInternetScreenText(const std::string& network) {
  return "Joined " + quoted(network) +
         ", but can't reach the internet through it. If it's a guest network with a sign-in or welcome page, "
         "the board can't open that page: ask the network's owner to let this board in by its MAC address "
         "(below), or use another network. " +
         kTryingAgain;
}

std::string macAddressScreenText(const uint8_t mac[6]) {
  static const char* hex = "0123456789ABCDEF";
  std::string text = "Wi-Fi MAC address: ";
  for (int i = 0; i < 6; i++) {
    if (i) text += ':';
    text += hex[mac[i] >> 4];
    text += hex[mac[i] & 0xF];
  }
  return text;
}

std::string wifiProblemLogText(WifiProblem problem) {
  switch (problem) {
    case WifiProblem::None:
      return "connected";
    case WifiProblem::NoKnownNetwork:
      return "no saved network in range";
    case WifiProblem::PasswordRejected:
      return "password rejected";
    case WifiProblem::Refused:
      return "connection refused";
    case WifiProblem::NoAnswer:
      return "join timed out";
  }
  return "";
}

std::string seenNetworksScreenText(const std::vector<SeenNetwork>& seen, size_t maxShown) {
  size_t hidden = 0;
  const std::vector<SeenNetwork> named = namedByStrength(seen, hidden);
  if (named.empty() && hidden == 0) return "The board sees no 2.4 GHz Wi-Fi networks.";
  std::string text = "2.4 GHz networks the board sees: ";
  const size_t shown = std::min(named.size(), maxShown);
  for (size_t i = 0; i < shown; i++) text += (i ? ", " : "") + quoted(named[i].name);
  std::vector<std::string> extras;
  if (named.size() > shown) extras.push_back(std::to_string(named.size() - shown) + " more");
  if (hidden) extras.push_back(hiddenText(hidden));
  if (shown == 0) {
    text += hiddenText(hidden);
  } else if (!extras.empty()) {
    text += ", and " + extras[0];
    if (extras.size() > 1) text += " and " + extras[1];
  }
  return text + ".";
}

std::string seenNetworksLogText(const std::vector<SeenNetwork>& seen) {
  size_t hidden = 0;
  const std::vector<SeenNetwork> named = namedByStrength(seen, hidden);
  std::string text = "networks seen:";
  if (named.empty() && hidden == 0) return text + " none";
  for (size_t i = 0; i < named.size(); i++) {
    text += (i ? ", " : " ") + quoted(named[i].name) + " " + std::to_string(named[i].rssi) + " dBm";
  }
  if (hidden) text += std::string(named.empty() ? " " : ", ") + hiddenText(hidden);
  return text;
}

}  // namespace tide
