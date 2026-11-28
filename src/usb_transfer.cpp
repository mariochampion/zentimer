#include "usb_transfer.h"
#include <LittleFS.h>

namespace {
constexpr uint32_t REPLY_TIMEOUT_MS = 3000;  // computer must answer within this
constexpr uint32_t DATA_TIMEOUT_MS = 2000;   // max gap between data bytes
constexpr size_t CHUNK = 256;                // must match CHUNK in scripts/quotes_bridge.py

// Wait for a line starting with "@@FILE:" (other lines are ignored)
bool readReply(String& line) {
  line = "";
  uint32_t start = millis();
  while (millis() - start < REPLY_TIMEOUT_MS) {
    if (!Serial.available()) { delay(1); continue; }
    char c = Serial.read();
    if (c == '\n') {
      if (line.startsWith("@@FILE:")) return true;
      line = "";
    } else if (c != '\r' && line.length() < 120) {
      line += c;
    }
  }
  return false;
}
}  // namespace

namespace usb {

bool requestFile(const char* name, const char* destPath, size_t maxBytes, String& msg) {
  while (Serial.available()) Serial.read();  // drop anything stale
  Serial.printf("\n@@FILE?%s\n", name);
  Serial.flush();

  String line;
  if (!readReply(line)) {
    msg = "No answer from computer (run scripts/quotes_bridge.py)";
    return false;
  }
  if (line.startsWith("@@FILE:ERR:")) {
    msg = line.substring(11);
    return false;
  }
  unsigned size = 0, sum = 0;
  if (sscanf(line.c_str(), "@@FILE:%u:%u", &size, &sum) != 2) {
    msg = "Bad reply from computer";
    return false;
  }
  if (size > maxBytes) {
    msg = "File too big (" + String(size / 1024) + " KB)";
    return false;
  }

  File f = LittleFS.open(destPath, "w");
  if (!f) {
    msg = "Can't write to storage";
    return false;
  }
  // Chunked with an ACK after each chunk is saved: flash writes briefly stall the
  // UART, so the computer must not send more until we're ready.
  uint8_t buf[CHUNK];
  size_t received = 0;
  uint32_t check = 0;
  bool timedOut = false;
  while (received < size && !timedOut) {
    size_t chunk = min((size_t)CHUNK, (size_t)(size - received));
    size_t got = 0;
    uint32_t lastByte = millis();
    while (got < chunk) {
      int avail = Serial.available();
      if (avail <= 0) {
        if (millis() - lastByte > DATA_TIMEOUT_MS) { timedOut = true; break; }
        delay(1);
        continue;
      }
      got += Serial.readBytes(buf + got, min((size_t)avail, chunk - got));
      lastByte = millis();
    }
    if (timedOut) break;
    f.write(buf, chunk);
    for (size_t i = 0; i < chunk; i++) check += buf[i];
    received += chunk;
    Serial.print("@@ACK\n");
    Serial.flush();
  }
  f.close();

  if (received < size) {
    LittleFS.remove(destPath);
    msg = "Transfer stopped early, try again";
    return false;
  }
  if (check != sum) {
    LittleFS.remove(destPath);
    msg = "Transfer garbled, try again";
    return false;
  }
  Serial.printf("[usb] received %s (%u bytes)\n", name, size);
  return true;
}

}  // namespace usb
