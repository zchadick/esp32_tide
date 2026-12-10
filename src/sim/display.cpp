#include "display.h"

#include <lvgl.h>

#include <cstring>
#include <vector>

#include "png.h"

namespace sim {

namespace {

lv_disp_draw_buf_t drawBuffer;
lv_disp_drv_t driver;
std::vector<lv_color_t> drawPixels(SCREEN_WIDTH * SCREEN_HEIGHT);
std::vector<lv_color_t> frame(SCREEN_WIDTH * SCREEN_HEIGHT);  // what the panel would show

void flush(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* pixels) {
  int width = area->x2 - area->x1 + 1;
  for (int y = area->y1; y <= area->y2; y++) {
    memcpy(&frame[y * SCREEN_WIDTH + area->x1], pixels, width * sizeof(lv_color_t));
    pixels += width;
  }
  lv_disp_flush_ready(drv);
}

}  // namespace

void displayInit() {
  lv_init();
  lv_disp_draw_buf_init(&drawBuffer, drawPixels.data(), nullptr, SCREEN_WIDTH * SCREEN_HEIGHT);
  lv_disp_drv_init(&driver);
  driver.hor_res = SCREEN_WIDTH;
  driver.ver_res = SCREEN_HEIGHT;
  driver.flush_cb = flush;
  driver.draw_buf = &drawBuffer;
  lv_disp_drv_register(&driver);
}

bool saveFrame(const std::string& path) {
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(nullptr);

  // RGB565 -> RGB888, as the panel would show it
  std::vector<uint8_t> rgb(SCREEN_WIDTH * SCREEN_HEIGHT * 3);
  for (size_t i = 0; i < frame.size(); i++) {
    uint16_t c = frame[i].full;
    uint8_t r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f, b = c & 0x1f;
    rgb[i * 3] = static_cast<uint8_t>((r << 3) | (r >> 2));
    rgb[i * 3 + 1] = static_cast<uint8_t>((g << 2) | (g >> 4));
    rgb[i * 3 + 2] = static_cast<uint8_t>((b << 3) | (b >> 2));
  }
  return writePng(path, SCREEN_WIDTH, SCREEN_HEIGHT, rgb);
}

}  // namespace sim
