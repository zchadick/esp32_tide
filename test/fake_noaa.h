// A stand-in for NOAA (and ETSS) serving the fixtures in test/fixtures (real responses, from MMM-TideChartSVG's
// tests): station records, offsets, predictions and observations by station and kind, and ETSS's
// station list and data. A POST is recorded as "<url> st=<id>".
// Tests run from the project folder, so the fixtures are read from there.
#pragma once

#include <fstream>
#include <functional>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "platform.h"
#include "recording.h"

inline std::string fixture(const std::string& name) {
  std::ifstream in("test/fixtures/" + name, std::ios::binary);
  std::stringstream out;
  out << in.rdbuf();
  return out.str();
}

struct FakeNoaa {
  std::vector<std::string> requested;
  std::function<bool(const std::string&)> fail = [](const std::string&) { return false; };   // → HTTP 500
  std::function<bool(const std::string&)> silent = [](const std::string&) { return false; };  // → no response
  std::map<std::string, std::string> override;  // fixture name → body

  tide::HttpResponse respond(const std::string& request, const std::string& name) {
    requested.push_back(request);
    tide::HttpResponse r;
    if (silent(request)) return r;
    r.reached = true;
    if (fail(request)) {
      r.status = 500;
      return r;
    }
    r.status = 200;
    r.body = override.count(name) ? override[name] : fixture(name);
    return r;
  }

  tide::HttpGet http() {
    return [this](const std::string& url) { return respond(url, sim::recordingName(url)); };
  }

  tide::HttpPost post() {
    return [this](const std::string& url, const std::string& form) {
      return respond(url + " " + form, sim::recordingName(url, form));
    };
  }

  int count(const std::string& pattern) const {
    int n = 0;
    for (const std::string& url : requested) n += std::regex_search(url, std::regex(pattern));
    return n;
  }
};
