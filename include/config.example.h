#pragma once

#include <Arduino.h>

// Hardware -----------------------------------------------------------------
// Three physical 8x32 panels mounted side-by-side. DISPLAY_ROTATION rotates the
// logical artwork clockwise while leaving the physical wiring unchanged.
constexpr uint8_t DATA_PIN = 13;
constexpr uint8_t PANEL_WIDTH = 8;
constexpr uint8_t PANEL_HEIGHT = 32;
constexpr uint8_t PANEL_COUNT = 3;
constexpr uint16_t DISPLAY_ROTATION = 270;
constexpr uint8_t PHYSICAL_WIDTH = PANEL_WIDTH * PANEL_COUNT;
constexpr uint8_t PHYSICAL_HEIGHT = PANEL_HEIGHT;
constexpr uint8_t MATRIX_WIDTH = (DISPLAY_ROTATION == 90 || DISPLAY_ROTATION == 270)
                                     ? PHYSICAL_HEIGHT : PHYSICAL_WIDTH;
constexpr uint8_t MATRIX_HEIGHT = (DISPLAY_ROTATION == 90 || DISPLAY_ROTATION == 270)
                                      ? PHYSICAL_WIDTH : PHYSICAL_HEIGHT;
constexpr uint16_t LED_COUNT = PHYSICAL_WIDTH * PHYSICAL_HEIGHT;
constexpr bool SERPENTINE_ROWS = true;
constexpr bool PANEL_ORDER_REVERSED = false;
constexpr bool PANEL_FLIP_X = false;
constexpr bool PANEL_FLIP_Y = false;
static_assert(DISPLAY_ROTATION == 0 || DISPLAY_ROTATION == 90 ||
              DISPLAY_ROTATION == 180 || DISPLAY_ROTATION == 270,
              "DISPLAY_ROTATION must be 0, 90, 180, or 270");

constexpr uint16_t MAX_MILLIAMPS = 5000;
constexpr uint8_t LED_INTENSITY_DEFAULT = 96;
constexpr uint8_t LED_INTENSITY_MAX = 180;

// Network ------------------------------------------------------------------
constexpr char DEVICE_HOSTNAME[] = "xmas-lights";
constexpr char WIFI_SSID[] = "YOUR_WIFI_NAME";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;

// Clock and daily display schedule -----------------------------------------
constexpr char TIMEZONE[] = "EET-2EEST,M3.5.0/3,M10.5.0/4";
constexpr char NTP_SERVER_1[] = "pool.ntp.org";
constexpr char NTP_SERVER_2[] = "time.google.com";
constexpr bool SCHEDULE_ENABLED_DEFAULT = false;
constexpr uint16_t SCHEDULE_ON_MINUTE_DEFAULT = 17 * 60;
constexpr uint16_t SCHEDULE_OFF_MINUTE_DEFAULT = 1 * 60;

// Over-the-air firmware updates --------------------------------------------
constexpr bool OTA_ENABLED = true;
constexpr uint16_t OTA_PORT = 3232;
constexpr char OTA_PASSWORD[] = "CHANGE_ME";
