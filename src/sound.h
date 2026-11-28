#pragma once
#include <stdint.h>

// Chimes: synthesised bell tones on the Bluetooth speaker when one is connected,
// otherwise plain tones on the onboard speaker connector (GPIO 26).
namespace sound {

constexpr uint8_t MAX_LEVEL = 10;  // volume steps: 0 (mute) .. 10 (loudest), 10% each

void begin();      // loads the saved volume level
void focusDone();  // end of a focus session
void breakDone();  // end of a break
void test();       // single short ding (speaker screen)

// Volume of the Bluetooth chimes, saved in NVS. The speaker's own volume buttons
// still apply on top. (The onboard-speaker fallback has no volume control.)
uint8_t level();
void setLevel(uint8_t level, bool save = true);  // save=false while dragging, then save on release

}  // namespace sound
