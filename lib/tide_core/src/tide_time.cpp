#include "tide_time.h"

#include <cctype>
#include <cstdio>

namespace tide {

namespace {

int64_t floorDiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

int daysInMonth(int year, int month) {
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return month == 2 && leap ? 29 : days[month - 1];
}

// A small reader for POSIX TZ rules
struct Reader {
  const std::string& s;
  size_t i = 0;
  bool done() const { return i >= s.size(); }
  char peek() const { return done() ? '\0' : s[i]; }
  bool take(char c) {
    if (peek() != c) return false;
    i++;
    return true;
  }
  bool name() {
    if (take('<')) {
      while (!done() && peek() != '>') i++;
      return take('>');
    }
    size_t start = i;
    while (!done() && std::isalpha(static_cast<unsigned char>(peek()))) i++;
    return i - start >= 3;
  }
  bool number(int& out, int maxDigits) {
    int digits = 0;
    out = 0;
    while (!done() && std::isdigit(static_cast<unsigned char>(peek())) && digits < maxDigits) {
      out = out * 10 + (s[i++] - '0');
      digits++;
    }
    return digits > 0;
  }
  // [+-]hh[:mm[:ss]] in ms
  bool duration(int64_t& out) {
    bool negative = false;
    if (take('-')) negative = true;
    else take('+');
    int h = 0, m = 0, sec = 0;
    if (!number(h, 3)) return false;
    if (take(':')) {
      if (!number(m, 2)) return false;
      if (take(':') && !number(sec, 2)) return false;
    }
    out = h * HOUR_MS + m * MINUTE_MS + sec * 1000LL;
    if (negative) out = -out;
    return true;
  }
};

}  // namespace

int64_t daysFromCivil(int year, int month, int day) {
  year -= month <= 2;
  const int64_t era = floorDiv(year, 400);
  const int64_t yoe = year - era * 400;
  const int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t days, int& year, int& month, int& day) {
  days += 719468;
  const int64_t era = floorDiv(days, 146097);
  const int64_t doe = days - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  year = static_cast<int>(yoe + era * 400 + (month <= 2));
}

int64_t utcMs(int year, int month, int day, int hour, int minute, int second) {
  // Let the month run over into following years, as Date.UTC does
  year += static_cast<int>(floorDiv(month - 1, 12));
  month = static_cast<int>((month - 1) - floorDiv(month - 1, 12) * 12) + 1;
  return (daysFromCivil(year, month, 1) + day - 1) * DAY_MS + hour * HOUR_MS + minute * MINUTE_MS + second * 1000LL;
}

bool TimeZone::parse(const std::string& rule, std::string& error) {
  Reader r{rule};
  int64_t posixStd = 0;
  if (!r.name() || !r.duration(posixStd)) {
    error = "time zone \"" + rule + "\": expected a POSIX TZ rule such as \"PST8PDT,M3.2.0,M11.1.0\"";
    return false;
  }
  stdOffset_ = -posixStd;  // POSIX offsets count hours west of Greenwich
  hasDst_ = false;
  if (r.done()) return true;

  if (!r.name()) {
    error = "time zone \"" + rule + "\": can't read the daylight time name";
    return false;
  }
  dstOffset_ = stdOffset_ + HOUR_MS;
  if (r.peek() != ',') {
    int64_t posixDst = 0;
    if (!r.duration(posixDst)) {
      error = "time zone \"" + rule + "\": can't read the daylight time offset";
      return false;
    }
    dstOffset_ = -posixDst;
  }
  Rule* rules[] = {&start_, &end_};
  for (Rule* out : rules) {
    int month = 0, week = 0, weekday = 0;
    if (!r.take(',') || !r.take('M') || !r.number(month, 2) || !r.take('.') || !r.number(week, 1) || !r.take('.') ||
        !r.number(weekday, 1) || month < 1 || month > 12 || week < 1 || week > 5 || weekday > 6) {
      error = "time zone \"" + rule + "\": daylight time needs start and end rules in the form \",Mm.w.d[/time]\"";
      return false;
    }
    out->month = month;
    out->week = week;
    out->weekday = weekday;
    out->timeMs = 2 * HOUR_MS;
    if (r.take('/') && !r.duration(out->timeMs)) {
      error = "time zone \"" + rule + "\": can't read a rule's time of day";
      return false;
    }
  }
  if (!r.done()) {
    error = "time zone \"" + rule + "\": unexpected text after the rules";
    return false;
  }
  hasDst_ = true;
  return true;
}

int64_t TimeZone::transition(int year, const Rule& rule, int64_t offsetBefore) const {
  const int firstWeekday = static_cast<int>((daysFromCivil(year, rule.month, 1) % 7 + 11) % 7);  // 1970-01-01: Thursday
  int day = 1 + (rule.weekday - firstWeekday + 7) % 7 + (rule.week - 1) * 7;
  while (day > daysInMonth(year, rule.month)) day -= 7;
  return utcMs(year, rule.month, day, 0, 0) + rule.timeMs - offsetBefore;
}

int64_t TimeZone::offsetAt(int64_t utc) const {
  if (!hasDst_) return stdOffset_;
  int year, month, day;
  civilFromDays(floorDiv(utc + stdOffset_, DAY_MS), year, month, day);
  const int64_t start = transition(year, start_, stdOffset_);
  const int64_t end = transition(year, end_, dstOffset_);
  const bool dst = start < end ? (utc >= start && utc < end) : !(utc >= end && utc < start);
  return dst ? dstOffset_ : stdOffset_;
}

LocalParts TimeZone::localParts(int64_t utc) const {
  const int64_t local = utc + offsetAt(utc);
  const int64_t days = floorDiv(local, DAY_MS);
  const int64_t ms = local - days * DAY_MS;
  LocalParts p;
  civilFromDays(days, p.year, p.month, p.day);
  p.hour = static_cast<int>(ms / HOUR_MS);
  p.minute = static_cast<int>(ms % HOUR_MS / MINUTE_MS);
  p.second = static_cast<int>(ms % MINUTE_MS / 1000);
  p.weekday = static_cast<int>((days % 7 + 11) % 7);
  return p;
}

int64_t TimeZone::localToUtc(int year, int month, int day, int hour, int minute) const {
  const int64_t guess = utcMs(year, month, day, hour, minute);
  int64_t result = guess - offsetAt(guess);
  const int64_t corrected = guess - offsetAt(result);
  if (corrected != result) result = corrected;
  return result;
}

int64_t localMidnight(int64_t utc, const TimeZone& zone, int daysAhead) {
  const LocalParts p = zone.localParts(utc);
  int year, month, day;
  civilFromDays(daysFromCivil(p.year, p.month, p.day) + daysAhead, year, month, day);
  return zone.localToUtc(year, month, day, 0, 0);
}

ChartWindow chartWindow(int64_t now, const TimeZone& zone) {
  return ChartWindow{localMidnight(now, zone, 0), localMidnight(now, zone, 1), localMidnight(now, zone, 2)};
}

int64_t nextTimeOfDay(int64_t now, const TimeZone& zone, int hour, int minute) {
  const LocalParts p = zone.localParts(now);
  for (int daysAhead = 0; daysAhead <= 2; daysAhead++) {
    int year, month, day;
    civilFromDays(daysFromCivil(p.year, p.month, p.day) + daysAhead, year, month, day);
    const int64_t at = zone.localToUtc(year, month, day, hour, minute);
    if (at > now) return at;
  }
  return now + DAY_MS;  // not reached
}

int64_t nextDailyRefresh(int64_t now, const TimeZone& zone) { return nextTimeOfDay(now, zone, 0, 1); }

std::string formatTime(int64_t utc, const TimeZone& zone) {
  const LocalParts p = zone.localParts(utc);
  char text[8];
  snprintf(text, sizeof text, "%02d:%02d", p.hour, p.minute);
  return text;
}

bool clockColonShown(int64_t utc) {
  int64_t second = utc / 1000;
  if (utc < 0 && utc % 1000 != 0) --second;  // floor, for times before 1970
  return second % 2 == 0;
}

namespace {
const char* const kDays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
}  // namespace

std::string formatDay(int64_t utc, const TimeZone& zone) { return kDays[zone.localParts(utc).weekday]; }

std::string formatDate(int64_t utc, const TimeZone& zone) {
  const LocalParts p = zone.localParts(utc);
  return std::string(kDays[p.weekday]) + ", " + kMonths[p.month - 1] + " " + std::to_string(p.day);
}

std::string formatLogTime(int64_t utc, const TimeZone& zone) {
  const LocalParts p = zone.localParts(utc);
  char text[24];
  snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d", p.year, p.month, p.day, p.hour, p.minute);
  return text;
}

}  // namespace tide
