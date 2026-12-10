#include "display.h"

#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <lvgl.h>

namespace board {

namespace {

constexpr int kWidth = 800;
constexpr int kHeight = 480;
constexpr int kDrawBufferLines = 20;  // LVGL renders this many lines at a time, then copies them out (32 KB)

// I2C bus shared by the CH422G IO expander and the GT911 touch controller (touch.cpp).
constexpr int kI2cSda = 8;
constexpr int kI2cScl = 9;

// The CH422G has no register map: each "I2C address" is a command.
constexpr uint8_t kCh422gMode = 0x24;    // system parameters: bit 0 = IO pins are outputs
constexpr uint8_t kCh422gOutput = 0x38;  // output levels of EXIO0..EXIO7

// EXIO bits on this board.
constexpr uint8_t kTouchReset = 1 << 1;  // active low
constexpr uint8_t kBacklight = 1 << 2;   // high = on
constexpr uint8_t kLcdReset = 1 << 3;    // active low
constexpr uint8_t kSdCs = 1 << 4;        // high = SD card not selected
// EXIO5 (USB_SEL) stays low, which selects USB rather than CAN on the native USB port.

uint8_t g_exio = 0;
volatile uint32_t g_frames = 0;

bool IRAM_ATTR onVsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t*, void*) {
    g_frames = g_frames + 1;
    return false;
}
esp_lcd_panel_handle_t g_panel = nullptr;
lv_disp_draw_buf_t g_drawBuf;
lv_disp_drv_t g_driver;

bool ch422gWrite(uint8_t command, uint8_t value) {
    Wire.beginTransmission(command);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool setExio(uint8_t value) {
    g_exio = value;
    return ch422gWrite(kCh422gOutput, value);
}

bool initPanel() {
    esp_lcd_rgb_panel_config_t config = {};
    config.clk_src = LCD_CLK_SRC_DEFAULT;
    // 13 MHz (about 32 frames/s) rather than Waveshare's 16 MHz: reading the frame buffer out of
    // PSRAM competes with Wi-Fi, TLS and JSON during a refresh, and at 16 MHz the screen visibly
    // jittered then. At 13 MHz it's steady or nearly so. 11 MHz is too slow for the panel (no picture).
    config.timings.pclk_hz = 13 * 1000 * 1000;
    config.timings.h_res = kWidth;
    config.timings.v_res = kHeight;
    config.timings.hsync_pulse_width = 4;
    config.timings.hsync_back_porch = 8;
    config.timings.hsync_front_porch = 8;
    config.timings.vsync_pulse_width = 4;
    config.timings.vsync_back_porch = 8;
    config.timings.vsync_front_porch = 8;
    config.timings.flags.pclk_active_neg = 1;
    config.data_width = 16;
    config.in_color_format = LCD_COLOR_FMT_RGB565;
    config.out_color_format = LCD_COLOR_FMT_RGB565;
    config.num_fbs = 1;
    // Bounce buffers in internal RAM keep the picture steady while PSRAM is busy (Wi-Fi, TLS, JSON,
    // LVGL drawing). 20 lines (2 x 32 KB) rather than Waveshare's 10, for more slack during refreshes.
    config.bounce_buffer_size_px = kWidth * 20;
    config.hsync_gpio_num = GPIO_NUM_46;
    config.vsync_gpio_num = GPIO_NUM_3;
    config.de_gpio_num = GPIO_NUM_5;
    config.pclk_gpio_num = GPIO_NUM_7;
    config.disp_gpio_num = GPIO_NUM_NC;
    const int data[16] = {14, 38, 18, 17, 10,       // B3..B7
                          39, 0, 45, 48, 47, 21,    // G2..G7
                          1, 2, 42, 41, 40};        // R3..R7
    for (int i = 0; i < 16; ++i) config.data_gpio_nums[i] = static_cast<gpio_num_t>(data[i]);
    config.flags.fb_in_psram = 1;

    esp_err_t err = esp_lcd_new_rgb_panel(&config, &g_panel);
    if (err == ESP_OK) err = esp_lcd_panel_reset(g_panel);
    if (err == ESP_OK) err = esp_lcd_panel_init(g_panel);
    if (err == ESP_OK) {
        esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
        callbacks.on_vsync = onVsync;
        err = esp_lcd_rgb_panel_register_event_callbacks(g_panel, &callbacks, nullptr);
    }
    if (err != ESP_OK) {
        Serial.printf("  RGB panel failed: %s\n", esp_err_to_name(err));
        return false;
    }
    return true;
}

// LVGL hands over a rendered area; copy it into the panel's frame buffer (in PSRAM)
void flush(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* pixels) {
    esp_lcd_panel_draw_bitmap(g_panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, pixels);
    lv_disp_flush_ready(drv);
}

}  // namespace

bool displayInit() {
    Serial.println("Display: IO expander (CH422G)");
    Wire.begin(kI2cSda, kI2cScl, 400000);
    // Backlight off, LCD held in reset, touch out of reset, SD card deselected
    if (!ch422gWrite(kCh422gMode, 0x01) || !setExio(kTouchReset | kSdCs)) {
        Serial.println("  FAILED (no answer on I2C)");
        return false;
    }
    delay(10);
    setExio(g_exio | kLcdReset);
    delay(100);

    Serial.println("Display: RGB panel");
    if (!initPanel()) return false;

    Serial.println("Display: LVGL");
    lv_init();
    const size_t pixels = kWidth * kDrawBufferLines;
    auto* buf = static_cast<lv_color_t*>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        Serial.println("  FAILED: no memory for the draw buffer");
        return false;
    }
    lv_disp_draw_buf_init(&g_drawBuf, buf, nullptr, pixels);
    lv_disp_drv_init(&g_driver);
    g_driver.hor_res = kWidth;
    g_driver.ver_res = kHeight;
    g_driver.flush_cb = flush;
    g_driver.draw_buf = &g_drawBuf;
    lv_disp_drv_register(&g_driver);
    return true;
}

void backlightOn() { setExio(g_exio | kBacklight); }

void backlightOff() { setExio(g_exio & ~kBacklight); }

uint32_t frameCount() { return g_frames; }

}  // namespace board
