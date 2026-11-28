#include "settings.h"
#include <Preferences.h>

namespace {
Preferences prefs;
}

namespace settings {
void begin() { prefs.begin("settings", false); }

String get(const char* key, const char* def) {
  return prefs.isKey(key) ? prefs.getString(key, def) : String(def);
}

void set(const char* key, const String& value) { prefs.putString(key, value); }

void remove(const char* key) {
  if (prefs.isKey(key)) prefs.remove(key);
}
}  // namespace settings
