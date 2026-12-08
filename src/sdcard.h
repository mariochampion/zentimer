#pragma once
#include <Arduino.h>
#include <vector>

// microSD card on the VSPI controller (CS 5, SCK 18, MISO 19, MOSI 23). FAT32 only.
// Chime files live in /chimes as WAV (recommended: 16-bit PCM, mono, 44.1 kHz).
namespace sdcard {

struct Chime {
  String name;          // file name, e.g. "singing-bowl.wav"
  uint16_t format;      // 1 = PCM
  uint16_t channels;
  uint32_t sampleRate;
  uint16_t bits;
  uint32_t dataOffset;  // where the samples start in the file
  uint32_t dataBytes;
  bool playable;        // PCM, 16-bit, mono or stereo, 22.05 or 44.1 kHz
  String problem;       // why not playable, if it isn't
  float seconds() const;
};

bool begin();            // mount the card and scan /chimes; false if no card
bool mounted();
const std::vector<Chime>& chimes();
void rescan();           // remount if needed and re-read /chimes (logs the result)

}  // namespace sdcard
