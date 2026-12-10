// Web requests for the simulator: live through curl (optionally saving each response), or replayed
// from saved responses (see lib/sim_support/src/recording.h for the file names)
#pragma once

#include <string>

#include "platform.h"

namespace sim {

struct Http {
  tide::HttpGet get;
  tide::HttpPost post;  // the ETSS surge forecast's station data
};

// Live requests through curl. With `recordDir`, every NOAA and ETSS response is also saved there. The
// root certificates the board trusts (NOAA's and ETSS's) are written to `caDir` for curl.
Http curlHttp(const std::string& recordDir, const std::string& caDir);

// Responses read from `dir` by recording name; a request with no saved response gets no response.
Http replayHttp(const std::string& dir);

}  // namespace sim
