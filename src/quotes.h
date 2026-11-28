#pragma once
#include <Arduino.h>

// Break quotes: one per line, blank lines and lines starting with '#' ignored.
// Two sources on LittleFS:
//   local  -> /break-quotes.txt    (sent from the computer: "Update local file" + scripts/quotes_bridge.py,
//                                   or `pio run -t uploadfs`, which also wipes the online copy)
//   online -> /quotes-online.txt   (downloaded from the URL set on the device)
namespace quotes {

enum class Source { Local, Online };

constexpr const char* LOCAL_NAME = "break-quotes.txt";  // name of the file on the computer
constexpr const char* LOCAL_PATH = "/break-quotes.txt";
constexpr const char* ONLINE_PATH = "/quotes-online.txt";
constexpr const char* INCOMING_TMP = "/quotes-incoming.tmp";  // USB transfer or download lands here first

void begin(Source preferred);  // mount storage, load preferred source (falls back to local)
bool use(Source s);            // reload from that file; false (and nothing changes) if missing/empty
// Validate INCOMING_TMP, move it into place for `s`, and switch to it. Keeps the old file if invalid.
bool install(Source s, String& msg);

// File name shown on screen: the local name, or the last part of the URL for online
String displayName(Source s, const String& url);

Source source();
size_t count();  // 0 means only the built-in fallback quote is loaded
const String& pick();  // random quote, avoids repeating the previous one

}  // namespace quotes
