#include "http.h"

#include <curl/curl.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "etss_root_ca.h"
#include "noaa_root_ca.h"
#include "recording.h"

namespace sim {

namespace fs = std::filesystem;

namespace {

size_t collect(char* data, size_t size, size_t count, void* body) {
  static_cast<std::string*>(body)->append(data, size * count);
  return size * count;
}

bool isEtss(const std::string& url) { return url.find("://slosh.nws.noaa.gov/") != std::string::npos; }

// One request; `form` is null for a GET
tide::HttpResponse perform(const std::string& url, const std::string* form, const std::string& recordDir,
                           const std::string& caDir) {
  tide::HttpResponse response;
  CURL* curl = curl_easy_init();
  if (!curl) return response;
  const std::string name = recordingName(url, form ? *form : "");
  // Trust only the root the board trusts for this host (NOAA's also serves DOH's services8.arcgis.com).
  // macOS's curl only takes it from a file.
  const std::string caFile = (fs::path(caDir) / (isEtss(url) ? "etss_root_ca.pem" : "noaa_root_ca.pem")).string();
  struct curl_slist* headers = curl_slist_append(nullptr, "Accept: application/json");
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  if (form) curl_easy_setopt(curl, CURLOPT_POSTFIELDS, form->c_str());
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
  curl_easy_setopt(curl, CURLOPT_CAINFO, caFile.c_str());
  const CURLcode result = curl_easy_perform(curl);
  if (result != CURLE_OK) {
    fprintf(stderr, "curl: %s (%s)\n", curl_easy_strerror(result), name.c_str());
  } else {
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    response.reached = true;
    response.status = static_cast<int>(status);
  }
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);

  if (!recordDir.empty() && response.ok() && !name.empty()) {
    std::ofstream(fs::path(recordDir) / name, std::ios::binary) << response.body;
  }
  return response;
}

tide::HttpResponse replay(const std::string& dir, const std::string& name) {
  tide::HttpResponse response;
  std::ifstream in(fs::path(dir) / name, std::ios::binary);
  if (name.empty() || !in) {
    fprintf(stderr, "replay: no saved response for %s\n", name.empty() ? "an unknown request" : name.c_str());
    return response;
  }
  std::stringstream body;
  body << in.rdbuf();
  response.reached = true;
  response.status = 200;
  response.body = body.str();
  return response;
}

}  // namespace

Http curlHttp(const std::string& recordDir, const std::string& caDir) {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  if (!recordDir.empty()) fs::create_directories(recordDir);
  fs::create_directories(caDir);
  std::ofstream(fs::path(caDir) / "noaa_root_ca.pem", std::ios::binary) << NOAA_ROOT_CA;
  std::ofstream(fs::path(caDir) / "etss_root_ca.pem", std::ios::binary) << ETSS_ROOT_CA;
  return Http{
      [recordDir, caDir](const std::string& url) { return perform(url, nullptr, recordDir, caDir); },
      [recordDir, caDir](const std::string& url, const std::string& form) { return perform(url, &form, recordDir, caDir); },
  };
}

Http replayHttp(const std::string& dir) {
  return Http{
      [dir](const std::string& url) { return replay(dir, recordingName(url)); },
      [dir](const std::string& url, const std::string& form) { return replay(dir, recordingName(url, form)); },
  };
}

}  // namespace sim
