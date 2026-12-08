#pragma once
#include <Arduino.h>

// Chimes: synthesised bell tones on the Bluetooth speaker when one is connected, otherwise
// on the onboard speaker connector (built-in DAC on GPIO 26). Same volume for both.
namespace sound {

constexpr uint8_t MAX_LEVEL = 10;  // volume steps: 0 (mute) .. 10 (loudest), 10% each

void begin();      // loads the saved volume level
void focusDone();  // end of a focus session
void breakDone();  // end of a break
void test();       // single short ding (speaker screen)

// Chime volume (Bluetooth and onboard), saved in NVS. A Bluetooth speaker's own volume
// buttons still apply on top.
uint8_t level();
void setLevel(uint8_t level, bool save = true);  // save=false while dragging, then save on release

// Chime played when focus or a break ends: a WAV file name in the SD card's /chimes folder,
// or "" for the built-in bell. Saved in NVS. Falls back to the bell if the file isn't there.
String chime();
void setChime(const String& fileName);
void preview(const String& fileName);  // play it now ("" = the built-in bell)

}  // namespace sound
