#include "network.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <sys/time.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <vector>

#include "app_settings.h"
#include "etss_root_ca.h"
#include "noaa_root_ca.h"

namespace board {

namespace {

// Any time before this means the clock hasn't been set yet (2024-01-01)
constexpr time_t kValidAfter = 1704067200;

// The networks in config.local.h
struct KnownNetwork {
    const char* ssid;
    const char* password;  // "" for an open network
};
constexpr KnownNetwork kNetworks[] = CONFIG_WIFI_NETWORKS;

// Time allowed to join a network once the scan has found it
constexpr uint32_t kJoinTimeoutMs = 10000;

// The last reason given for a disconnect, written by the Wi-Fi event task. 0: none since reset.
std::atomic<uint8_t> g_disconnectReason{0};

void onDisconnected(arduino_event_id_t, arduino_event_info_t info) {
    const uint8_t reason = info.wifi_sta_disconnected.reason;
    if (reason != WIFI_REASON_ASSOC_LEAVE) g_disconnectReason = reason;  // ASSOC_LEAVE: the board left by itself
}

// Collects a response body. Large bodies (two days of 6-minute predictions) land in PSRAM, because big
// allocations go there automatically when PSRAM is enabled.
class StringSink : public Stream {
public:
    explicit StringSink(std::string& out) : out_(out) {}
    size_t write(uint8_t c) override {
        out_.push_back(static_cast<char>(c));
        return 1;
    }
    size_t write(const uint8_t* data, size_t size) override {
        out_.append(reinterpret_cast<const char*>(data), size);
        return size;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}

private:
    std::string& out_;
};

}  // namespace

void wifiStart() {
#ifdef CONFIG_HOSTNAME
    WiFi.setHostname(CONFIG_HOSTNAME);  // the name the router sees (DHCP); must come before WiFi.mode()
#endif
    WiFi.mode(WIFI_STA);
    // Reconnecting is left to wifiKeepConnected(), which scans again and so can also switch to the
    // other network. The driver's own auto-reconnect would only retry the last one.
    WiFi.setAutoReconnect(false);
    WiFi.onEvent(onDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
}

WifiAttempt wifiKeepConnected() {
    WifiAttempt result;
    if (wifiConnected()) return result;
    WiFi.disconnect();  // stop any join still running, so the scan can start

    // The configured networks in range, strongest first
    struct Candidate {
        const KnownNetwork* network;
        int32_t rssi;
        int32_t channel;
        uint8_t bssid[6];
    };
    std::vector<Candidate> candidates;
    const int found = WiFi.scanNetworks();
    for (int i = 0; i < found; i++) {
        result.seen.push_back(tide::SeenNetwork{WiFi.SSID(i).c_str(), WiFi.RSSI(i)});
        for (const KnownNetwork& known : kNetworks) {
            if (WiFi.SSID(i) != known.ssid) continue;
            Candidate c{&known, WiFi.RSSI(i), WiFi.channel(i), {}};
            memcpy(c.bssid, WiFi.BSSID(i), sizeof(c.bssid));
            candidates.push_back(c);
        }
    }
    WiFi.scanDelete();
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.rssi > b.rssi; });
    if (candidates.empty()) {
        result.problem = tide::WifiProblem::NoKnownNetwork;
        result.detail = found < 0 ? "scan failed" : std::to_string(found) + " networks seen";
        return result;
    }

    // Try each in turn (the strongest access point of each network only); `problem` is the first failure's
    for (const Candidate& c : candidates) {
        const bool tried = std::any_of(result.failures.begin(), result.failures.end(),
                                       [&](const tide::JoinFailure& f) { return f.name == c.network->ssid; });
        if (tried) continue;
        g_disconnectReason = 0;
        WiFi.begin(c.network->ssid, c.network->password, c.channel, c.bssid);
        const uint32_t started = millis();
        while (!wifiConnected() && millis() - started < kJoinTimeoutMs) delay(100);
        if (wifiConnected()) return WifiAttempt{};
        const uint8_t reason = g_disconnectReason;
        WiFi.disconnect();
        const tide::WifiProblem problem = tide::classifyWifiFailure(reason);
        if (result.problem == tide::WifiProblem::None) result.problem = problem;
        result.failures.push_back(tide::JoinFailure{c.network->ssid, problem});
        result.detail += std::string(result.detail.empty() ? "" : "; ") + c.network->ssid + ": " +
                         (reason ? WiFi.STA.disconnectReasonName(static_cast<wifi_err_reason_t>(reason)) : "no reason given");
    }
    return result;
}

bool wifiConnected() { return WiFi.status() == WL_CONNECTED; }

std::string wifiNetworkName() { return WiFi.SSID().c_str(); }

std::vector<std::string> wifiSavedNames() {
    std::vector<std::string> names;
    for (const KnownNetwork& known : kNetworks) names.push_back(known.ssid);
    return names;
}

void wifiMacAddress(uint8_t mac[6]) { WiFi.macAddress(mac); }

void timeStart() { configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov"); }

bool timeValid() { return time(nullptr) > kValidAfter; }

int64_t nowMs() {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

namespace {

// One HTTPS request; `form` is null for a GET. Each host is checked against its own root only: ETSS
// against ISRG Root X1; NOAA and DOH's ArcGIS services (the oyster warning) against DigiCert Global Root G2.
tide::HttpResponse httpsRequest(const tide::Logger& log, const std::string& url, const std::string* form) {
    tide::HttpResponse response;
    if (!wifiConnected()) return response;

    WiFiClientSecure client;
    const bool etss = url.find("://slosh.nws.noaa.gov/") != std::string::npos;
    client.setCACert(etss ? ETSS_ROOT_CA : NOAA_ROOT_CA);
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(15000);
    http.setTimeout(30000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(client, url.c_str())) {
        log(tide::LogLevel::Warn, "HTTPS: could not start the request");
        return response;
    }
    http.addHeader("Accept", "application/json");
    int code;
    if (form) {
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        code = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(form->data())), form->size());
    } else {
        code = http.GET();
    }
    if (code <= 0) {
        log(tide::LogLevel::Warn, std::string("HTTPS: ") + HTTPClient::errorToString(code).c_str());
        http.end();
        return response;
    }
    const int size = http.getSize();
    if (size > 0) response.body.reserve(size);
    StringSink sink(response.body);
    if (http.writeToStream(&sink) < 0) {
        log(tide::LogLevel::Warn, "HTTPS: response cut off");
        http.end();
        return tide::HttpResponse{};
    }
    http.end();
    response.reached = true;
    response.status = code;
    return response;
}

}  // namespace

tide::HttpGet httpsGet(tide::Logger log) {
    return [log](const std::string& url) { return httpsRequest(log, url, nullptr); };
}

tide::HttpPost httpsPost(tide::Logger log) {
    return [log](const std::string& url, const std::string& form) { return httpsRequest(log, url, &form); };
}

}  // namespace board
