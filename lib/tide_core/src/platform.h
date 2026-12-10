// What the tide logic needs from the outside world. The board, the desktop simulator and the
// tests each supply their own versions, so the logic itself never touches hardware.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace tide {

struct HttpResponse {
  bool reached = false;  // false: no response at all (no network, DNS or TLS failure, timeout)
  int status = 0;        // HTTP status code when reached
  std::string body;
  bool ok() const { return reached && status >= 200 && status < 300; }
};

// GET a URL (blocking) and return the response
using HttpGet = std::function<HttpResponse(const std::string& url)>;

// POST a form (application/x-www-form-urlencoded, e.g. "st=9447130") to a URL (blocking): the ETSS
// surge forecast's station data
using HttpPost = std::function<HttpResponse(const std::string& url, const std::string& form)>;

// Current time as UTC milliseconds
using Clock = std::function<int64_t()>;

enum class LogLevel { Debug, Info, Warn, Error };
using Logger = std::function<void(LogLevel, const std::string&)>;

}  // namespace tide
