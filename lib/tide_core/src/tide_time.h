// Time zone math from UTC milliseconds, with no dependence on the device's own time zone setting.
//
// MMM-TideChartSVG takes an IANA name ("America/Los_Angeles") and uses the browser's Intl. The board
// has no time zone database, so the zone is a POSIX TZ rule instead ("PST8PDT,M3.2.0,M11.1.0"): a
// standard offset, and optionally a daylight offset with the rules for when it starts and ends.
// Only the "Mm.w.d" rule form is supported (every current zone can be written with it).
#pragma once

#include <cstdint>
#include <string>

namespace tide {

constexpr int64_t MINUTE_MS = 60LL * 1000;
constexpr int64_t HOUR_MS = 60 * MINUTE_MS;
constexpr int64_t DAY_MS = 24 * HOUR_MS;

// Days since 1970-01-01 for a calendar date, and back (proleptic Gregorian)
int64_t daysFromCivil(int year, int month, int day);
void civilFromDays(int64_t days, int& year, int& month, int& day);

// UTC milliseconds for a UTC calendar time (like JavaScript's Date.UTC; values may run over, e.g. day 32)
int64_t utcMs(int year, int month, int day, int hour, int minute, int second = 0);

struct LocalParts {
  int year, month, day;  // month 1-12
  int hour, minute, second;
  int weekday;           // 0 = Sunday
};

class TimeZone {
 public:
  // Parse a POSIX TZ rule. Returns false (with a message) if it can't be read.
  bool parse(const std::string& rule, std::string& error);

  // The zone's offset from UTC at a moment, in ms (e.g. -8 h for Pacific standard time)
  int64_t offsetAt(int64_t utc) const;
  LocalParts localParts(int64_t utc) const;
  // The moment a local date and time happens (as MMM-TideChartSVG's localToUtc; in the hour skipped
  // when daylight time starts, an hour later than written)
  int64_t localToUtc(int year, int month, int day, int hour, int minute) const;

 private:
  struct Rule {
    int month = 0, week = 0, weekday = 0;  // Mm.w.d (week 5 = last)
    int64_t timeMs = 2 * HOUR_MS;          // local time of day of the change
  };
  int64_t transition(int year, const Rule& rule, int64_t offsetBefore) const;

  int64_t stdOffset_ = 0;  // ms, local - UTC
  int64_t dstOffset_ = 0;
  bool hasDst_ = false;
  Rule start_, end_;
};

// The chart's window: local midnight today to local midnight the day after tomorrow. `mid` is local
// midnight tomorrow (the day divider).
struct ChartWindow {
  int64_t start = 0, mid = 0, end = 0;
};
int64_t localMidnight(int64_t utc, const TimeZone& zone, int daysAhead);
ChartWindow chartWindow(int64_t now, const TimeZone& zone);

// The next moment, strictly after `now`, when the local clock reads hour:minute. 00:01 is the daily
// predictions fetch; also used for the daily reboot and the screen's off hours.
int64_t nextTimeOfDay(int64_t now, const TimeZone& zone, int hour, int minute);
int64_t nextDailyRefresh(int64_t now, const TimeZone& zone);

// "15:42" (24-hour)
std::string formatTime(int64_t utc, const TimeZone& zone);
// The header clock's colon blinks: shown in even seconds, hidden in odd ones
bool clockColonShown(int64_t utc);
// "Mon"
std::string formatDay(int64_t utc, const TimeZone& zone);
// "Wed, Dec 9" (under the clock)
std::string formatDate(int64_t utc, const TimeZone& zone);
// "2026-12-09 21:05" (the log)
std::string formatLogTime(int64_t utc, const TimeZone& zone);

}  // namespace tide
