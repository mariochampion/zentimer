#include "quotes.h"
#include <LittleFS.h>
#include <vector>

namespace {
std::vector<String> list;
quotes::Source current = quotes::Source::Local;
bool fallback = false;
int lastIndex = -1;
const String FALLBACK = "Stand up. Stretch. Look at something far away.";

// The TFT's built-in fonts are ASCII only: map common UTF-8 punctuation
// (smart quotes, dashes, ellipsis, nbsp) to ASCII and drop anything else.
String toAscii(const String& in) {
  String out;
  out.reserve(in.length());
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = in[i];
    if (c < 0x80) { out += (char)c; continue; }
    if (c == 0xE2 && i + 2 < in.length() && (uint8_t)in[i + 1] == 0x80) {
      uint8_t d = in[i + 2];
      i += 2;
      if (d == 0x98 || d == 0x99) out += '\'';
      else if (d == 0x9C || d == 0x9D) out += '"';
      else if (d == 0x93 || d == 0x94) out += '-';
      else if (d == 0xA6) out += "...";
      continue;
    }
    if (c == 0xC2 && i + 1 < in.length() && (uint8_t)in[i + 1] == 0xA0) {
      out += ' ';
      i += 1;
      continue;
    }
    // Skip the rest of any other multi-byte character
    while (i + 1 < in.length() && ((uint8_t)in[i + 1] & 0xC0) == 0x80) i++;
  }
  return out;
}

bool loadFile(const char* path, std::vector<String>& into) {
  into.clear();
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  while (f.available()) {
    String line = toAscii(f.readStringUntil('\n'));
    line.trim();  // also strips \r from Windows line endings
    if (line.length() == 0 || line.startsWith("#")) continue;
    into.push_back(line);
  }
  f.close();
  return !into.empty();
}

const char* pathFor(quotes::Source s) {
  return s == quotes::Source::Online ? quotes::ONLINE_PATH : quotes::LOCAL_PATH;
}
}  // namespace

namespace quotes {

void begin(Source preferred) {
  if (!LittleFS.begin(false)) {
    Serial.println("[quotes] LittleFS not mounted (run: pio run -t uploadfs)");
  }
  if (!use(preferred) && preferred == Source::Online) use(Source::Local);
  if (list.empty()) {
    list.push_back(FALLBACK);
    fallback = true;
  }
  Serial.printf("[quotes] %u loaded from %s\n", (unsigned)count(),
                current == Source::Online ? "online copy" : "local file");
}

bool use(Source s) {
  std::vector<String> fresh;
  if (!loadFile(pathFor(s), fresh)) {
    Serial.printf("[quotes] %s missing or empty\n", pathFor(s));
    return false;
  }
  list.swap(fresh);
  current = s;
  fallback = false;
  lastIndex = -1;
  return true;
}

bool install(Source s, String& msg) {
  std::vector<String> check;
  if (!loadFile(INCOMING_TMP, check)) {
    LittleFS.remove(INCOMING_TMP);
    msg = "New file has no quotes, kept the old one";
    return false;
  }
  if (LittleFS.exists(pathFor(s))) LittleFS.remove(pathFor(s));
  if (!LittleFS.rename(INCOMING_TMP, pathFor(s))) {
    msg = "Couldn't save the new file";
    return false;
  }
  use(s);
  msg = "Updated: " + String(count()) + " quotes";
  return true;
}

String displayName(Source s, const String& url) {
  if (s == Source::Local) return LOCAL_NAME;
  String name = url;
  int q = name.indexOf('?');
  if (q >= 0) name = name.substring(0, q);
  int slash = name.lastIndexOf('/');
  if (slash >= 0) name = name.substring(slash + 1);
  return name.isEmpty() ? String("online file") : name;
}

Source source() { return current; }

size_t count() { return fallback ? 0 : list.size(); }

const String& pick() {
  int i = 0;
  if (list.size() > 1) {
    do { i = esp_random() % list.size(); } while (i == lastIndex);
  }
  lastIndex = i;
  return list[i];
}

}  // namespace quotes
