#pragma once
// If the panel's picture stream is starved (flash writes, heavy Wi-Fi) the ESP32-S3 can lose its place and
// show the whole picture shifted until it is restarted. panelResync() asks the driver to restart the stream
// at the next frame, which puts a shifted picture right again. It is a recovery step, not a cure.
#include <Arduino_GFX_Library.h>
#include <esp_lcd_panel_rgb.h>

#if !defined(ESP_ARDUINO_VERSION_MAJOR) || ESP_ARDUINO_VERSION_MAJOR != 3
#error "Build with Arduino core 3.x (see platformio.ini). Arduino_GFX silently drops the bounce buffer on other versions."
#endif

// Arduino_GFX keeps the driver handle private and offers no accessor. Naming a private member in an explicit
// template instantiation is allowed by the C++ standard, so the library does not have to be patched.
typedef esp_lcd_panel_handle_t Arduino_ESP32RGBPanel::*PanelHandleMember;
PanelHandleMember panelHandleMember();
template <PanelHandleMember M> struct PanelHandleAccess {
  friend PanelHandleMember panelHandleMember() { return M; }
};
template struct PanelHandleAccess<&Arduino_ESP32RGBPanel::_panel_handle>;

static esp_lcd_panel_handle_t panelHandle = nullptr;
// Call once, after gfx->begin().
inline void panelResyncBegin(Arduino_ESP32RGBPanel *p) { panelHandle = p->*panelHandleMember(); }
inline void panelResync() {
  if (!panelHandle) return;
  esp_err_t e = esp_lcd_rgb_panel_restart(panelHandle);
  if (e != ESP_OK) Serial.printf("Panel re-sync failed: %s\n", esp_err_to_name(e));
}
