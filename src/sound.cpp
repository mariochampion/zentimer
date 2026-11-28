#include "sound.h"
#include <Arduino.h>
#include "bt_speaker.h"
#include "config.h"
#include "settings.h"

namespace {
constexpr uint8_t DEFAULT_LEVEL = 6;  // about as loud as before the volume control existed
uint8_t currentLevel = DEFAULT_LEVEL;

// Ears hear loudness roughly logarithmically, so square the level: equal steps sound
// more even than a straight line. Level 10 = 0.9 peak (headroom, never clips).
float gainFor(uint8_t level) {
  float f = (float)level / sound::MAX_LEVEL;
  return 0.9f * f * f;
}

// Bluetooth speaker if connected (synthesised in bt_speaker.cpp), otherwise the
// onboard speaker connector (silent if nothing is plugged in).
void play(const uint16_t* notes, size_t n, uint16_t ms) {
  uint16_t durs[8];
  for (size_t i = 0; i < n && i < 8; i++) durs[i] = (i == n - 1) ? ms * 4 : ms + 60;
  if (bt::playNotes(notes, durs, n)) {
    Serial.println("[sound] -> bluetooth");
    return;
  }
  Serial.println("[sound] -> onboard speaker");
  for (size_t i = 0; i < n; i++) {
    tone(PIN_SPEAKER, notes[i], ms);
    delay(ms + 30);  // short and only at session end, so blocking is fine
  }
  noTone(PIN_SPEAKER);
}
}  // namespace

namespace sound {
void begin() {
  pinMode(PIN_SPEAKER, OUTPUT);
  int saved = settings::get(settings::VOLUME, String(DEFAULT_LEVEL).c_str()).toInt();
  currentLevel = (saved >= 0 && saved <= MAX_LEVEL) ? saved : DEFAULT_LEVEL;
  bt::setGain(gainFor(currentLevel));
}

uint8_t level() { return currentLevel; }

void setLevel(uint8_t lvl, bool save) {
  if (lvl > MAX_LEVEL) lvl = MAX_LEVEL;
  currentLevel = lvl;
  bt::setGain(gainFor(lvl));
  if (save) {
    settings::set(settings::VOLUME, String(lvl));
    Serial.printf("[sound] volume %u/%u saved (gain %.2f)\n", lvl, MAX_LEVEL, gainFor(lvl));
  }
}

void focusDone() {
  static const uint16_t notes[] = {784, 988, 1175};  // G5 B5 D6, rising
  Serial.println("[sound] focus done chime");
  play(notes, 3, 180);
}

void breakDone() {
  static const uint16_t notes[] = {1175, 988, 784};  // falling: back to work
  Serial.println("[sound] break done chime");
  play(notes, 3, 180);
}

void test() {
  static const uint16_t notes[] = {988};
  play(notes, 1, 180);
}
}  // namespace sound
