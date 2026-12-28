// The tide chart on the Waveshare ESP32-S3-Touch-LCD-7.
//
// Two tasks:
//  - the Arduino loop (the UI task) runs LVGL and is the only code that touches LVGL;
//  - the network task connects to Wi-Fi, sets the clock, and runs the NOAA, ETSS and DOH fetches
//    (TideService).
// They share a small mailbox under a mutex: a status line, the latest TideState, and whether a fetch
// is running (the station name turns blue while loading).
// A double tap on the touchscreen asks the network task to fetch right away (see manual_refresh.h).
//
// Serial (115200 baud, UART USB-C port) logs start-up, each fetch, and free memory every minute.
// The board restarts once a day at CONFIG_DAILY_REBOOT_HOUR:MINUTE, local time. A minute before, the
// screen flashes solid colors (see screen_schedule.h). The backlight is off during the
// CONFIG_SCREEN_OFF/ON hours, with the screen black; a double tap wakes it until the next off time.
// A note in RTC memory carries the time and any wake across the daily reboot.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <atomic>
#include <string>

#include "app_settings.h"
#include "display.h"
#include "easter_egg.h"
#include "json_memory.h"
#include "manual_refresh.h"
#include "network.h"
#include "screen_schedule.h"
#include "tide_service.h"
#include "touch.h"
#include "ui.h"
#include "wifi_problem.h"

namespace {

// JSON parsing memory in PSRAM: ArduinoJson's small pools would otherwise fill internal RAM, which
// the display's bounce buffers and TLS need
struct PsramAllocator : ArduinoJson::Allocator {
    void* allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }
    void deallocate(void* p) override { heap_caps_free(p); }
    void* reallocate(void* p, size_t size) override { return heap_caps_realloc(p, size, MALLOC_CAP_SPIRAM); }
};
PsramAllocator g_psramAllocator;

struct Mailbox {
    SemaphoreHandle_t lock = nullptr;
    std::string status;
    bool statusChanged = false;
    std::string wifiNotice;  // bottom right: the MAC address while Wi-Fi has a problem
    bool wifiNoticeChanged = false;
    tide::TideState state;
    bool stateChanged = false;
    int64_t rebootAt = 0;    // set by the network task once the clock is set (for the flash)
    int64_t wokenUntil = 0;  // set by the UI task (saved in the restart note)
};

Mailbox g_mail;
std::atomic<bool> g_loading{false};
std::atomic<bool> g_manualRefresh{false};  // set by a double tap, cleared when the fetch starts
TaskHandle_t g_networkTask = nullptr;

tide::Settings g_settings;
tide::ChartOptions g_chartOptions;
std::string g_settingsError;  // a setting that can't be used (shown on screen; nothing runs)

// Left in RTC memory by the daily reboot (it survives a software restart, not a power cut)
struct RestartNote {
    uint32_t magic;
    int64_t savedAt;     // UTC ms just before the restart
    int64_t wokenUntil;  // ScreenSchedule::wokenUntil()
};
constexpr uint32_t kRestartNoteMagic = 0x71de7e0f;
RTC_NOINIT_ATTR RestartNote g_restartNote;

bool g_haveRestartClock = false;
int64_t g_restartClockBase = 0;  // UTC ms at millis() == 0, roughly

bool g_screenLit = true;
std::atomic<bool> g_wakeRequested{false};  // a double tap while dark

// EASTER EGG (see lib/tide_core/src/easter_egg.h; on purpose not documented anywhere else)
tide::EasterEggSchedule* g_egg = nullptr;
std::atomic<bool> g_eggDismissed{false};  // a double tap while it shows

void postStatus(const std::string& text) {
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.status = text;
    g_mail.statusChanged = true;
    xSemaphoreGive(g_mail.lock);
}

// Show or hide the board's MAC address at the bottom right (a network's owner may need it to let
// the board in). Network task only.
void showMacAddress(bool show) {
    static bool shown = false;
    if (show == shown) return;
    shown = show;
    std::string text;
    if (show) {
        uint8_t mac[6] = {};
        board::wifiMacAddress(mac);
        text = tide::macAddressScreenText(mac);
    }
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.wifiNotice = text;
    g_mail.wifiNoticeChanged = true;
    xSemaphoreGive(g_mail.lock);
}

void postState(const tide::TideState& state) {
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.state = state;
    g_mail.stateChanged = true;
    xSemaphoreGive(g_mail.lock);
}

void logLine(tide::LogLevel level, const std::string& message) {
    static const char* names[] = {"debug", "info", "warn", "error"};
    const std::string when = board::timeValid() ? tide::formatLogTime(board::nowMs(), g_settings.zone)
                                                : ("+" + std::to_string(millis() / 1000) + "s");
    Serial.printf("[%s] %s: %s\n", when.c_str(), names[static_cast<int>(level)], message.c_str());
}

constexpr uint32_t kWifiRetryMs = 5000;        // between tries to join Wi-Fi while not connected
constexpr uint32_t kNoInternetAfterMs = 30000;  // no time from SNTP this long after joining: no internet

// One try to join Wi-Fi. Logs a failure when its kind changes, or once a minute while it lasts, and
// shows the MAC address while it fails. Returns the text for the screen ("" once connected).
std::string tryWifi() {
    static tide::WifiProblem lastLogged = tide::WifiProblem::None;
    static uint32_t lastLoggedAt = 0;
    const board::WifiAttempt attempt = board::wifiKeepConnected();
    showMacAddress(attempt.problem != tide::WifiProblem::None);
    if (attempt.problem == tide::WifiProblem::None) {
        lastLogged = tide::WifiProblem::None;
        return "";
    }
    if (attempt.problem != lastLogged || millis() - lastLoggedAt >= 60000) {
        logLine(tide::LogLevel::Warn, "Wi-Fi: " + tide::wifiProblemLogText(attempt.problem) + " (" + attempt.detail + ")");
        if (attempt.problem == tide::WifiProblem::NoKnownNetwork) {
            logLine(tide::LogLevel::Warn, "Wi-Fi: " + tide::seenNetworksLogText(attempt.seen));
        }
        lastLogged = attempt.problem;
        lastLoggedAt = millis();
    }
    return attempt.failures.empty() ? tide::noSavedNetworkScreenText(board::wifiSavedNames(), attempt.seen)
                                    : tide::joinFailuresScreenText(attempt.failures);
}

// Wi-Fi, clock, then fetches forever
void networkTask(void*) {
    postStatus("Connecting to Wi-Fi\xE2\x80\xA6");
    logLine(tide::LogLevel::Info, "connecting to Wi-Fi");
    board::wifiStart();
    for (;;) {
        const std::string problemText = tryWifi();
        if (problemText.empty()) break;
        postStatus("Connecting to Wi-Fi\xE2\x80\xA6\n\n" + problemText);
        vTaskDelay(pdMS_TO_TICKS(kWifiRetryMs));
    }
    logLine(tide::LogLevel::Info, "Wi-Fi connected to " + board::wifiNetworkName());

    postStatus("Waiting for time\xE2\x80\xA6");
    board::timeStart();
    // A guest network's sign-in page lets the board join but blocks everything else, SNTP included
    const uint32_t waitStarted = millis();
    bool noInternetShown = false;
    while (!board::timeValid()) {
        if (!noInternetShown && millis() - waitStarted >= kNoInternetAfterMs) {
            noInternetShown = true;
            logLine(tide::LogLevel::Warn, "no time from SNTP after " + std::to_string(kNoInternetAfterMs / 1000) +
                                              " s: the network may not reach the internet (sign-in page?)");
            postStatus("Waiting for time\xE2\x80\xA6\n\n" + tide::noInternetScreenText(board::wifiNetworkName()));
            showMacAddress(true);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    showMacAddress(false);
    logLine(tide::LogLevel::Info, "clock set");
    postStatus("Loading tides\xE2\x80\xA6");

    tide::TideService service(g_settings, board::httpsGet(logLine), board::nowMs, logLine, board::httpsPost(logLine));
#ifdef BOARD_TEST_REBOOT_EVERY_MIN
    // Testing only: reboot at the next whole multiple of this many minutes
    constexpr int64_t kEvery = BOARD_TEST_REBOOT_EVERY_MIN * tide::MINUTE_MS;
    const int64_t rebootAt = (board::nowMs() / kEvery + 1) * kEvery;
    logLine(tide::LogLevel::Warn, "test build: rebooting every " + std::to_string(BOARD_TEST_REBOOT_EVERY_MIN) + " min");
#else
    const int64_t rebootAt = tide::nextTimeOfDay(board::nowMs(), g_settings.zone, CONFIG_DAILY_REBOOT_HOUR, CONFIG_DAILY_REBOOT_MINUTE);
#endif
    logLine(tide::LogLevel::Info, "daily reboot at " + tide::formatLogTime(rebootAt, g_settings.zone));
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    g_mail.rebootAt = rebootAt;
    xSemaphoreGive(g_mail.lock);
    bool wasConnected = true;
    for (;;) {
        // Daily restart (checked between fetches, never during one)
        if (board::nowMs() >= rebootAt) {
            logLine(tide::LogLevel::Info, "daily reboot");
            xSemaphoreTake(g_mail.lock, portMAX_DELAY);
            g_restartNote.wokenUntil = g_mail.wokenUntil;
            xSemaphoreGive(g_mail.lock);
            g_restartNote.savedAt = board::nowMs();
            g_restartNote.magic = kRestartNoteMagic;
            Serial.flush();
            ESP.restart();
        }
        if (!board::wifiConnected()) {
            if (wasConnected) logLine(tide::LogLevel::Warn, "Wi-Fi lost");
            wasConnected = false;
            static uint32_t lastTry = 0;
            if (lastTry == 0 || millis() - lastTry >= kWifiRetryMs) {
                lastTry = millis();
                tryWifi();  // the screen keeps the chart; the log has the details, the corner the MAC address
            }
        }
        if (!wasConnected && board::wifiConnected()) {
            logLine(tide::LogLevel::Info, "Wi-Fi reconnected to " + board::wifiNetworkName());
            wasConnected = true;
        }
        if (g_manualRefresh.exchange(false)) {
            logLine(tide::LogLevel::Info, "fetch: double tap");
            service.requestRefresh();
        }
        if (board::nowMs() >= service.nextDue()) {
            g_loading = true;
            const uint32_t started = millis();
            const bool changed = service.poll();
            g_loading = false;
            const tide::TideState& s = service.state();
            logLine(tide::LogLevel::Debug, "fetch took " + std::to_string((millis() - started) / 1000) + " s");
            if (!s.hasData && s.lastFetchNoResponse && board::wifiConnected()) {
                // Joined, clock set, but no response at all: likely a sign-in page that let SNTP through
                postStatus("Couldn't load the tides (" + s.error + ").\n\n" + tide::noInternetScreenText(board::wifiNetworkName()));
                showMacAddress(true);
            } else if (changed) {
                postState(s);
                if (board::wifiConnected()) showMacAddress(false);
            }
        }
        // Wait a second, or less if a double tap asks for a fetch
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    }
}

// Poll the touchscreen; a double tap asks for a fetch unless one is running or the last double-tap
// fetch was under CONFIG_TOUCH_REFRESH_COOLDOWN_MS ago
void checkTouch(uint32_t now) {
    static tide::DoubleTapDetector doubleTap;
    static tide::ManualRefreshGate gate(CONFIG_TOUCH_REFRESH_COOLDOWN_MS);
    static uint32_t lastPoll = 0;
    if (now - lastPoll < 20) return;
    lastPoll = now;
    int x = 0, y = 0;
    const bool touched = board::touchRead(x, y);
    if (!doubleTap.update(touched, x, y, now)) return;
    if (!g_screenLit) g_wakeRequested = true;
    if (ui::eggShowing()) g_eggDismissed = true;
    if (!board::timeValid() || g_loading || g_manualRefresh) {
        logLine(tide::LogLevel::Debug, "double tap ignored (not ready or already fetching)");
    } else if (!gate.tryStart(now)) {
        logLine(tide::LogLevel::Debug, "double tap ignored (cooldown)");
    } else {
        g_manualRefresh = true;
        if (g_networkTask != nullptr) xTaskNotifyGive(g_networkTask);
    }
}

tide::ScreenHours screenHours() {
#if defined(BOARD_TEST_SCREEN_OFF_MIN) && defined(BOARD_TEST_SCREEN_ON_MIN)
    // Testing only: off and on as minutes after local midnight
    tide::ScreenHours h;
    h.offHour = BOARD_TEST_SCREEN_OFF_MIN / 60;
    h.offMinute = BOARD_TEST_SCREEN_OFF_MIN % 60;
    h.onHour = BOARD_TEST_SCREEN_ON_MIN / 60;
    h.onMinute = BOARD_TEST_SCREEN_ON_MIN % 60;
    return h;
#else
    return appScreenHours();
#endif
}

tide::ScreenSchedule* g_schedule = nullptr;

// The time for the screen schedule: the real clock once set, else the restart note's estimate.
// False if neither is known (a cold start before SNTP), when the screen stays lit.
bool screenClock(int64_t& now) {
    if (board::timeValid()) {
        now = board::nowMs();
        return true;
    }
    if (!g_haveRestartClock) return false;
    now = g_restartClockBase + millis();
    return true;
}

// Light or darken the screen by the schedule, and show the pre-reboot flash. UI task only.
void updateScreen() {
    int64_t now = 0;
    if (g_schedule == nullptr || !screenClock(now)) return;

    if (g_wakeRequested.exchange(false) && !g_screenLit) {
        g_schedule->wake(now);
        logLine(tide::LogLevel::Info, "screen woken by double tap until " + tide::formatLogTime(g_schedule->wokenUntil(), g_settings.zone));
        xSemaphoreTake(g_mail.lock, portMAX_DELAY);
        g_mail.wokenUntil = g_schedule->wokenUntil();
        xSemaphoreGive(g_mail.lock);
    }

    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    const int64_t rebootAt = g_mail.rebootAt;
    xSemaphoreGive(g_mail.lock);

    const bool lit = g_schedule->screenOn(now);
    const int64_t flash = rebootAt > 0 ? tide::flashColorAt(now, rebootAt) : -1;
    ui::showCover(flash >= 0 ? flash : (lit ? -1 : 0x000000));

    if (lit == g_screenLit) return;
    g_screenLit = lit;
    if (lit) {
        lv_refr_now(nullptr);  // draw the chart before the light comes on
        board::backlightOn();
        logLine(tide::LogLevel::Info, "screen on");
    } else {
        board::backlightOff();
        const tide::ScreenHours h = screenHours();
        logLine(tide::LogLevel::Info, "screen off until " + tide::formatLogTime(tide::nextTimeOfDay(now, g_settings.zone, h.onHour, h.onMinute), g_settings.zone));
    }
}

// EASTER EGG: when the "O-BEE" poster shows (lib/tide_core/src/easter_egg.h has the whole story).
// Never in the night's off hours (even woken: falling due then picks a new time); otherwise it waits
// while a fetch runs or one is asked for, during the reboot flash, and before the first chart. Any of
// those, or a double tap, ends a showing early. UI task only.
void updateEgg(uint32_t now) {
    if (!tide::EASTER_EGG_ENABLED || g_egg == nullptr) return;
    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    const int64_t rebootAt = g_mail.rebootAt;
    xSemaphoreGive(g_mail.lock);
    const bool clockSet = board::timeValid();
    const bool flashing = clockSet && rebootAt > 0 && tide::flashColorAt(board::nowMs(), rebootAt) >= 0;
    const bool blocked = !g_screenLit || g_loading || g_manualRefresh || flashing || !ui::hasChart();
    if (ui::eggShowing()) {
        if (blocked || g_eggDismissed.exchange(false)) {
            ui::eggStop();
            logLine(tide::LogLevel::Debug, "easter egg: ended early");
        } else {
            ui::eggTick(now);
        }
        return;
    }
    g_eggDismissed = false;
    if (!g_egg->due(now)) return;
    if (!clockSet || tide::inScreenOffHours(board::nowMs(), screenHours(), g_settings.zone)) {
        g_egg->postpone(now);
        logLine(tide::LogLevel::Debug, "easter egg: due at night or before the clock is set, next in " +
                                           std::to_string((g_egg->nextAt() - now) / 60000) + " min");
        return;
    }
    if (blocked) return;  // try again in a moment
    const uint32_t duration = g_egg->begin(now);
    ui::eggStart(now, duration, g_egg->random().next());
    logLine(tide::LogLevel::Info, "easter egg: shown for " + std::to_string(duration) + " ms" +
                                      (ui::eggShowing() ? "" : " (failed: no PSRAM for its buffers)") + ", next in " +
                                      std::to_string((g_egg->nextAt() - now) / 60000) + " min");
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("=== Tide chart ===");
    Serial.printf("PSRAM %lu bytes, heap %lu bytes free\n", static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreeHeap()));

    g_mail.lock = xSemaphoreCreateMutex();
    tide::setJsonAllocator(&g_psramAllocator);
    const bool settingsOk = appSettings(g_settings, g_chartOptions, g_settingsError);
    if (!settingsOk) Serial.printf("Settings: %s\n", g_settingsError.c_str());
    g_schedule = new tide::ScreenSchedule(screenHours(), g_settings.zone);
    if (tide::EASTER_EGG_ENABLED) {
#ifdef BOARD_TEST_EGG_EVERY_MIN
        // Testing only: the easter egg every this many minutes
        constexpr uint32_t kEggGap = BOARD_TEST_EGG_EVERY_MIN * 60000u;
        g_egg = new tide::EasterEggSchedule(esp_random(), millis(), kEggGap, kEggGap);
        Serial.printf("test build: easter egg every %d min\n", BOARD_TEST_EGG_EVERY_MIN);
#else
        g_egg = new tide::EasterEggSchedule(esp_random(), millis());
#endif
    }

    // After the daily reboot, the restart note gives the time and any wake (read once, then cleared)
    const esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_SW && g_restartNote.magic == kRestartNoteMagic) {
        g_haveRestartClock = true;
        g_restartClockBase = g_restartNote.savedAt - static_cast<int64_t>(millis());
        g_schedule->restoreWake(g_restartNote.wokenUntil);
        g_mail.wokenUntil = g_restartNote.wokenUntil;
        Serial.println("Restarted by the daily reboot");
    }
    g_restartNote.magic = 0;

    if (!board::displayInit()) {
        Serial.println("Display failed; stopping.");
        return;
    }
    ui::create(g_chartOptions, appStationName(), g_settings.query.stationID, g_settings.shellfish);
    if (!settingsOk) ui::showStatus("Settings problem: " + g_settingsError);
    // Dark at start-up only after a daily reboot inside the off hours (a cold start shows its status)
    int64_t now = 0;
    g_screenLit = !screenClock(now) || g_schedule->screenOn(now);
    if (!g_screenLit) ui::showCover(0x000000);
    lv_timer_handler();  // draw the first screen before the backlight comes on
    if (g_screenLit) board::backlightOn();
    Serial.printf("Display ready, screen %s\n", g_screenLit ? "on" : "off (night)");
    board::touchInit();

    // Core 0 also runs Wi-Fi; the Arduino loop (LVGL) runs on core 1
    if (settingsOk) xTaskCreatePinnedToCore(networkTask, "network", 16384, nullptr, 1, &g_networkTask, 0);
}

void loop() {
    static uint32_t lastTick = millis();
    static bool shownLoading = false;
    static uint32_t lastMemoryLog = 0;

    const uint32_t now = millis();
    lv_tick_inc(now - lastTick);
    lastTick = now;

    // The station name stays blue for at least 2 seconds, so a quick fetch is still visible
    static uint32_t loadingShownAt = 0;
    const bool loadingNow = g_loading;
    if (loadingNow && !shownLoading) {
        shownLoading = true;
        loadingShownAt = now;
        ui::setLoading(true);
    } else if (!loadingNow && shownLoading && now - loadingShownAt >= 2000) {
        shownLoading = false;
        ui::setLoading(false);
    }

    xSemaphoreTake(g_mail.lock, portMAX_DELAY);
    if (g_mail.statusChanged) {
        g_mail.statusChanged = false;
        ui::showStatus(g_mail.status);
    }
    if (g_mail.wifiNoticeChanged) {
        g_mail.wifiNoticeChanged = false;
        ui::showWifiNotice(g_mail.wifiNotice);
    }
    if (g_mail.stateChanged) {
        g_mail.stateChanged = false;
        const uint32_t started = millis();
        ui::show(g_mail.state, board::nowMs());
        Serial.printf("chart drawn in %lu ms\n", static_cast<unsigned long>(millis() - started));
    }
    xSemaphoreGive(g_mail.lock);

    if (board::timeValid()) ui::tick(board::nowMs());
    checkTouch(now);
    static uint32_t lastScreenCheck = 0;
    if (now - lastScreenCheck >= 250) {
        lastScreenCheck = now;
        updateScreen();
    }
    updateEgg(now);

    if (now - lastMemoryLog >= 60000) {
        lastMemoryLog = now;
        static uint32_t lastFrames = 0;
        const uint32_t frames = board::frameCount();
        Serial.printf("memory: heap %lu free (min %lu), PSRAM %lu free; screen %.1f frames/s\n",
                      static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getMinFreeHeap()),
                      static_cast<unsigned long>(ESP.getFreePsram()), (frames - lastFrames) / 60.0);
        lastFrames = frames;
    }

    lv_timer_handler();
    delay(5);
}
