#pragma once
#include <Arduino.h>

// Small key/value settings kept in NVS (survive reboots and firmware flashes,
// but not a full flash erase). Keys must be <= 15 characters.
namespace settings {
constexpr const char* QUOTES_URL = "url";
constexpr const char* WIFI_SSID = "ssid";
constexpr const char* WIFI_PASS = "pass";
constexpr const char* QUOTES_SOURCE = "qsrc";  // "local" or "online"
constexpr const char* FOCUS_CHOICE = "fsel";   // index into FOCUS_MINUTES picked on the menu
constexpr const char* BREAK_CHOICE = "bsel";   // index into BREAK_MINUTES picked on the menu
constexpr const char* VOLUME = "vol";          // chime volume level 0..10
constexpr const char* CHIME = "chime";         // chime file in /chimes on the SD card, "" = built-in bell
constexpr const char* DOWNLOAD_PENDING = "dl";  // "1": next boot downloads quotes before Bluetooth starts
constexpr const char* WIFI_SETUP_PENDING = "wm";  // "1": next boot opens Wi-Fi setup with Bluetooth held off
constexpr const char* BOOT_SCREEN = "boot";        // "settings": next boot opens Settings (one-shot)

void begin();
String get(const char* key, const char* def = "");
void set(const char* key, const String& value);
void remove(const char* key);
}  // namespace settings
