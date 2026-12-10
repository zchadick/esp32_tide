// The settings from config.local.h (or the example's placeholders if it doesn't exist yet; or
// tools/readme/config.h for the README's screen image), turned
// into the tide logic's settings. Settings that can be checked at compile time stop the build;
// the time zone is checked at start-up and an error is shown on screen.
#pragma once

#if defined(TIDE_README_SCREEN)
#include "../tools/readme/config.h"  // the README's screen image (env:readme)
#elif __has_include("config.local.h")
#include "config.local.h"
#else
#warning "include/config.local.h not found: using the placeholder values in config.example.h"
#include "config.example.h"
#endif

#include <cstring>
#include <string>

#include "chart_model.h"
#include "screen_schedule.h"
#include "tide_service.h"

#ifndef CONFIG_WIFI_NETWORKS
#error "config.local.h: set CONFIG_WIFI_NETWORKS (see config.example.h)"
#endif
#ifndef CONFIG_STATION_ID
#error "config.local.h: set CONFIG_STATION_ID (see config.example.h)"
#endif
#ifndef CONFIG_TIMEZONE
#error "config.local.h: set CONFIG_TIMEZONE (see config.example.h)"
#endif
#ifndef CONFIG_UNITS
#define CONFIG_UNITS "english"
#endif
#ifndef CONFIG_DATUM
#define CONFIG_DATUM "MLLW"
#endif
#ifndef CONFIG_OBSERVATION_INTERVAL_MS
#define CONFIG_OBSERVATION_INTERVAL_MS (15 * 60 * 1000)
#endif
#ifndef CONFIG_DAILY_REBOOT_HOUR
#define CONFIG_DAILY_REBOOT_HOUR 4
#endif
#ifndef CONFIG_DAILY_REBOOT_MINUTE
#define CONFIG_DAILY_REBOOT_MINUTE 0
#endif
#ifndef CONFIG_TOUCH_REFRESH_COOLDOWN_MS
#define CONFIG_TOUCH_REFRESH_COOLDOWN_MS (30 * 1000)
#endif
#ifndef CONFIG_SCREEN_OFF_HOUR
#define CONFIG_SCREEN_OFF_HOUR 0
#endif
#ifndef CONFIG_SCREEN_OFF_MINUTE
#define CONFIG_SCREEN_OFF_MINUTE 0
#endif
#ifndef CONFIG_SCREEN_ON_HOUR
#define CONFIG_SCREEN_ON_HOUR 6
#endif
#ifndef CONFIG_SCREEN_ON_MINUTE
#define CONFIG_SCREEN_ON_MINUTE 0
#endif

static_assert(CONFIG_OBSERVATION_INTERVAL_MS >= 6 * 60 * 1000,
              "CONFIG_OBSERVATION_INTERVAL_MS must be at least 6 minutes (NOAA publishes every 6)");
#ifdef CONFIG_GRID_STEP
static_assert(CONFIG_GRID_STEP > 0, "CONFIG_GRID_STEP must be above 0");
#endif
#if defined(CONFIG_EXTREME_LOW) != defined(CONFIG_EXTREME_HIGH)
#error "config.local.h: set both CONFIG_EXTREME_LOW and CONFIG_EXTREME_HIGH, or neither"
#endif
#ifdef CONFIG_ETSS_THRESHOLD
static_assert(CONFIG_ETSS_THRESHOLD > 0, "CONFIG_ETSS_THRESHOLD must be above 0 (a height in the chart's units)");
#endif
#if defined(CONFIG_ETSS_STATION) && !defined(CONFIG_ETSS_THRESHOLD)
#error "config.local.h: CONFIG_ETSS_STATION does nothing without CONFIG_ETSS_THRESHOLD"
#endif
#if defined(CONFIG_SHELLFISH_ZONES) != defined(CONFIG_SHELLFISH_BEACH)
#error "config.local.h: set both CONFIG_SHELLFISH_ZONES and CONFIG_SHELLFISH_BEACH, or neither"
#endif
#ifdef CONFIG_SHELLFISH_BEACH
static_assert(CONFIG_SHELLFISH_BEACH > 0, "CONFIG_SHELLFISH_BEACH must be a DOH BEACHID (a number above 0)");
#endif
#ifdef CONFIG_EXTREME_LOW
static_assert(CONFIG_EXTREME_LOW < CONFIG_EXTREME_HIGH, "CONFIG_EXTREME_LOW must be below CONFIG_EXTREME_HIGH");
#endif

// The tide logic's settings. False (with a message for the screen) if the time zone or units can't
// be used.
inline bool appSettings(tide::Settings& settings, tide::ChartOptions& chart, std::string& error) {
  if (!settings.zone.parse(CONFIG_TIMEZONE, error)) return false;
  const std::string units = CONFIG_UNITS;
  if (units != "english" && units != "metric") {
    error = "CONFIG_UNITS must be \"english\" or \"metric\"";
    return false;
  }
  settings.query.stationID = CONFIG_STATION_ID;
  settings.query.datum = CONFIG_DATUM;
  settings.query.units = units;
  settings.observationIntervalMs = CONFIG_OBSERVATION_INTERVAL_MS;
#ifdef CONFIG_ETSS_THRESHOLD
  settings.etss = true;
  settings.etssThreshold = CONFIG_ETSS_THRESHOLD;
#endif
#ifdef CONFIG_ETSS_STATION
  settings.etssStation = CONFIG_ETSS_STATION;
  if (settings.etssStation.empty() ||
      settings.etssStation.find_first_not_of("0123456789") != std::string::npos) {
    error = "CONFIG_ETSS_STATION must be a NOAA station ID, e.g. \"9447130\"";
    return false;
  }
#endif
#ifdef CONFIG_SHELLFISH_ZONES
  settings.shellfish = true;
  settings.shellfishBeach = CONFIG_SHELLFISH_BEACH;
  if (!tide::parseZoneList(CONFIG_SHELLFISH_ZONES, settings.shellfishZones, error)) {
    error = "CONFIG_SHELLFISH_ZONES: " + error;
    return false;
  }
#endif

  chart.zone = settings.zone;
  chart.units = units == "metric" ? tide::Units::Metric : tide::Units::English;
  chart.datum = CONFIG_DATUM;
#ifdef CONFIG_MEAN_SEA_LEVEL
  chart.hasMeanSeaLevel = true;
  chart.meanSeaLevel = CONFIG_MEAN_SEA_LEVEL;
#endif
#ifdef CONFIG_GRID_STEP
  chart.gridStep = CONFIG_GRID_STEP;
#endif
#ifdef CONFIG_EXTREME_LOW
  chart.hasExtremeRange = true;
  chart.extremeLow = CONFIG_EXTREME_LOW;
  chart.extremeHigh = CONFIG_EXTREME_HIGH;
#endif
  return true;
}

// The station name setting, or "" to use NOAA's
inline std::string appStationName() {
#ifdef CONFIG_STATION_NAME
  return CONFIG_STATION_NAME;
#else
  return "";
#endif
}

inline tide::ScreenHours appScreenHours() {
  tide::ScreenHours h;
  h.offHour = CONFIG_SCREEN_OFF_HOUR;
  h.offMinute = CONFIG_SCREEN_OFF_MINUTE;
  h.onHour = CONFIG_SCREEN_ON_HOUR;
  h.onMinute = CONFIG_SCREEN_ON_MINUTE;
  return h;
}
