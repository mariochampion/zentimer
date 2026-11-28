#pragma once
#include <Arduino.h>

// Wi-Fi is only switched on for a specific job (scan, test, download) and then
// turned off again, to leave the radio and RAM to Bluetooth.
namespace net {

struct Network {
  char ssid[33];
  int rssi;
  bool open;
};

// Scan nearby networks: unique names, strongest first. Blocks ~2-4 s.
size_t scan(Network* out, size_t max);

// Connect (blocks up to timeoutMs). Leaves Wi-Fi on when it succeeds; call off() after.
bool connect(const String& ssid, const String& pass, uint32_t timeoutMs = 15000);

void off();

// GET `url` (http or https) and write the body to `path` on LittleFS.
// Rejects HTML responses and bodies over maxBytes. `msg` explains failures.
bool download(const String& url, const char* path, size_t maxBytes, String& msg);

}  // namespace net
