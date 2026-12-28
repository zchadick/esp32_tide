// Desktop simulator: runs the same screen and tide logic as the board, drawing into memory and
// saving the screen as a PNG. Open <out>/index.html in a browser to watch the latest frame.
//
//   program                          live: NOAA data, fetching like the board, until stopped
//   program --once                   live: one fetch, save the frame, exit
//   program --record DIR             live, also saving every NOAA response into DIR
//   program --replay DIR --at "YYYY-MM-DD HH:MM"
//                                    saved responses (e.g. test/fixtures) at a local time
//     --minutes N --step M           ...then move the clock on N minutes, a frame every M (default 60)
//   --station ID                     a station other than config.local.h's
//   --out DIR                        where frames go (default sim_out)
//   --egg [--seed N]                 after the first fetch, play the easter egg (see
//                                    lib/tide_core/src/easter_egg.h) and save its frames to
//                                    <out>/egg/ with index.html to play them, then exit
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "app_settings.h"
#include "display.h"
#include "easter_egg.h"
#include "http.h"
#include "tide_service.h"
#include "ui.h"

namespace fs = std::filesystem;

namespace {

struct Options {
  bool once = false;
  std::string recordDir;
  std::string replayDir;
  std::string at;
  int minutes = 0;
  int step = 60;
  std::string station;
  std::string outDir = "sim_out";
  bool egg = false;
  uint32_t seed = 2026;
};

void usage() {
  fprintf(stderr,
          "usage: program [--once] [--record DIR] [--replay DIR --at \"YYYY-MM-DD HH:MM\" [--minutes N] [--step M]]\n"
          "               [--station ID] [--out DIR] [--egg [--seed N]]\n");
}

bool parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool hasValue = i + 1 < argc;
    if (arg == "--once") o.once = true;
    else if (arg == "--record" && hasValue) o.recordDir = argv[++i];
    else if (arg == "--replay" && hasValue) o.replayDir = argv[++i];
    else if (arg == "--at" && hasValue) o.at = argv[++i];
    else if (arg == "--minutes" && hasValue) o.minutes = atoi(argv[++i]);
    else if (arg == "--step" && hasValue) o.step = atoi(argv[++i]);
    else if (arg == "--station" && hasValue) o.station = argv[++i];
    else if (arg == "--out" && hasValue) o.outDir = argv[++i];
    else if (arg == "--egg") o.egg = true;
    else if (arg == "--seed" && hasValue) o.seed = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 10));
    else return false;
  }
  if (!o.replayDir.empty()) return !o.at.empty() && o.recordDir.empty() && o.step > 0;
  return o.at.empty() && o.minutes == 0;
}

int64_t realNow() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// A page that shows <out>/latest.png and reloads it every 2 seconds
void writeViewer(const std::string& outDir) {
  std::ofstream(fs::path(outDir) / "index.html") << R"(<!doctype html>
<html><head><meta charset="utf-8"><title>Tide chart simulator</title>
<style>body{margin:0;background:#222;display:flex;justify-content:center;align-items:center;height:100vh}
img{width:800px;height:480px;image-rendering:pixelated;box-shadow:0 0 0 12px #000,0 0 0 13px #444}</style></head>
<body><img id="screen" src="latest.png" alt="simulated screen">
<script>setInterval(()=>{document.getElementById("screen").src="latest.png?"+Date.now()},2000)</script>
</body></html>
)";
}

// "2026-11-09_1530" local time, for frame file names
std::string frameName(int64_t ms, const tide::TimeZone& zone) {
  std::string clock = tide::formatLogTime(ms, zone);  // "2026-11-09 15:30"
  clock[10] = '_';
  clock.erase(13, 1);
  return clock;
}

// EASTER EGG (lib/tide_core/src/easter_egg.h): one 3-second showing over the current chart, a frame
// every 40 ms of simulated time, into <out>/egg/NNN.png, and a page that plays them in a loop
bool saveEgg(const std::string& outDir, uint32_t seed) {
  if (!tide::EASTER_EGG_ENABLED) {
    fprintf(stderr, "the easter egg is turned off (EASTER_EGG_ENABLED)\n");
    return false;
  }
  const fs::path dir = fs::path(outDir) / "egg";
  fs::create_directories(dir);
  constexpr uint32_t kDuration = 3000, kStep = 40;
  ui::eggStart(0, kDuration, seed);
  if (!ui::eggShowing()) {
    fprintf(stderr, "the easter egg didn't start\n");
    return false;
  }
  int count = 0;
  for (uint32_t t = 0;; t += kStep) {
    const bool showing = ui::eggTick(t);
    char name[16];
    snprintf(name, sizeof name, "%03d.png", count++);
    if (!sim::saveFrame((dir / name).string())) return false;
    if (!showing) break;  // the last frame is the chart again
  }
  std::ofstream page(dir / "index.html");
  page << "<!doctype html>\n<html><head><meta charset=\"utf-8\"><title>Easter egg frames</title>\n"
          "<style>body{margin:0;background:#222;color:#bbb;font:14px sans-serif;display:flex;flex-direction:column;"
          "align-items:center;justify-content:center;height:100vh}img{width:800px;height:480px;"
          "box-shadow:0 0 0 12px #000,0 0 0 13px #444}p{margin-top:24px}</style></head>\n"
          "<body><img id=\"f\" src=\"000.png\" alt=\"frame\"><p id=\"n\"></p><script>\n"
       << "const count=" << count << ",step=" << kStep << ";\n"
       << "const frames=[];for(let i=0;i<count;i++){const im=new Image();im.src=String(i).padStart(3,'0')+'.png';frames.push(im);}\n"
          "let i=0;function show(){document.getElementById('f').src=frames[i].src;"
          "document.getElementById('n').textContent='frame '+(i+1)+' of '+count;"
          "const last=i===count-1;i=(i+1)%count;setTimeout(show,last?2000:step);}show();\n"
          "</script></body></html>\n";
  fprintf(stderr, "easter egg: %d frames in %s (open index.html there)\n", count, dir.string().c_str());
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parseArgs(argc, argv, options)) {
    usage();
    return 2;
  }

  tide::Settings settings;
  tide::ChartOptions chartOptions;
  std::string error;
  if (!appSettings(settings, chartOptions, error)) {
    fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  if (!options.station.empty()) settings.query.stationID = options.station;

  const bool replaying = !options.replayDir.empty();
  int64_t simulatedNow = 0;
  if (replaying) {
    int y, mo, d, h, mi;
    if (sscanf(options.at.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5) {
      usage();
      return 2;
    }
    simulatedNow = settings.zone.localToUtc(y, mo, d, h, mi);
  }
  tide::Clock clock = replaying ? tide::Clock([&] { return simulatedNow; }) : tide::Clock(realNow);
  const tide::TimeZone zone = settings.zone;
  tide::Logger log = [&](tide::LogLevel level, const std::string& message) {
    static const char* names[] = {"debug", "info", "warn", "error"};
    fprintf(stderr, "[%s] %s: %s\n", tide::formatLogTime(clock(), zone).c_str(), names[static_cast<int>(level)], message.c_str());
  };

  fs::create_directories(fs::path(options.outDir) / "frames");
  writeViewer(options.outDir);
  const sim::Http http = replaying ? sim::replayHttp(options.replayDir) : sim::curlHttp(options.recordDir, options.outDir);
  tide::TideService service(settings, http.get, clock, log, http.post);

  sim::displayInit();
  ui::create(chartOptions, appStationName(), settings.query.stationID, settings.shellfish);

  const std::string latest = (fs::path(options.outDir) / "latest.png").string();
  auto save = [&] {
    const std::string frame = (fs::path(options.outDir) / "frames" / (frameName(clock(), zone) + ".png")).string();
    const bool saved = sim::saveFrame(frame) && sim::saveFrame(latest);
    log(saved ? tide::LogLevel::Info : tide::LogLevel::Error, std::string(saved ? "frame " : "could not save frame ") + frame);
  };
  auto pollAndShow = [&] {
    ui::setLoading(true);
    const bool changed = service.poll();
    ui::setLoading(false);
    if (changed) ui::show(service.state(), clock());
    ui::tick(clock());
  };

  if (replaying) {
    const int64_t end = simulatedNow + options.minutes * tide::MINUTE_MS;
    for (;;) {
      pollAndShow();
      save();
      if (options.egg) return saveEgg(options.outDir, options.seed) ? 0 : 1;
      if (simulatedNow + options.step * tide::MINUTE_MS > end) break;
      simulatedNow += options.step * tide::MINUTE_MS;
    }
    return 0;
  }

  log(tide::LogLevel::Info, "live mode; open " + (fs::path(options.outDir) / "index.html").string() + " to watch");
  int64_t savedMinute = -1;
  for (;;) {
    if (clock() >= service.nextDue()) {
      pollAndShow();
      save();
      savedMinute = clock() / tide::MINUTE_MS;
      if (options.egg) return saveEgg(options.outDir, options.seed) ? 0 : 1;
      if (options.once) break;
    } else if (clock() / tide::MINUTE_MS != savedMinute) {
      savedMinute = clock() / tide::MINUTE_MS;
      ui::tick(clock());
      sim::saveFrame(latest);
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
  return 0;
}
