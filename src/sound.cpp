#include "sound.h"
#include <Arduino.h>
#include <driver/i2s.h>
#include <math.h>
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

// ---------- Onboard speaker ("SPEAK" connector, amplifier fed from GPIO 26) ----------
// The ESP32's built-in 8-bit DAC on GPIO 26, driven by I2S0 with DMA, so playback never
// blocks the UI. A background task streams continuously: silence (held at mid-scale, so
// there's no pop when a chime starts) or the same bell tones the Bluetooth path plays.
// Only DAC channel 2 (GPIO 26) is enabled: channel 1 is GPIO 25, the touch controller's clock.
constexpr uint32_t DAC_RATE = 22050;
constexpr size_t DAC_FRAMES = 256;  // per DMA write (~12 ms)
constexpr size_t MAX_NOTES = 8;

portMUX_TYPE dacLock = portMUX_INITIALIZER_UNLOCKED;
uint16_t reqFreq[MAX_NOTES], reqDur[MAX_NOTES];
size_t reqCount = 0;
volatile uint32_t reqSeq = 0;  // bumped for each new chime
volatile float dacGain = 0.32f;
bool dacReady = false;

void dacTask(void*) {
  static uint16_t frames[DAC_FRAMES * 2];  // stereo frames; only the left one reaches GPIO 26
  uint32_t playingSeq = 0;
  uint16_t freqs[MAX_NOTES], durs[MAX_NOTES];
  size_t count = 0, note = 0;
  uint32_t sampleInNote = 0;
  float phase = 0;
  bool active = false;

  for (;;) {
    if (reqSeq != playingSeq) {
      portENTER_CRITICAL(&dacLock);
      playingSeq = reqSeq;
      count = reqCount;
      memcpy(freqs, reqFreq, sizeof(freqs));
      memcpy(durs, reqDur, sizeof(durs));
      portEXIT_CRITICAL(&dacLock);
      note = 0;
      sampleInNote = 0;
      phase = 0;
      active = count > 0;
    }
    for (size_t i = 0; i < DAC_FRAMES; i++) {
      float s = 0;
      if (active) {
        uint32_t noteSamples = (uint32_t)durs[note] * DAC_RATE / 1000;
        float t = (float)sampleInNote / DAC_RATE;
        float env = fminf(1.0f, t / 0.005f) * expf(-t * 4.0f);  // 5 ms attack, bell-like decay
        s = (sinf(phase) + 0.3f * sinf(2.0f * phase)) / 1.3f * env * dacGain;
        phase += 2.0f * (float)M_PI * freqs[note] / DAC_RATE;
        if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
        if (++sampleInNote >= noteSamples) {
          sampleInNote = 0;
          phase = 0;
          if (++note >= count) active = false;
        }
      }
      int v = 128 + (int)(s * 127.0f);  // DAC is unsigned 8-bit, from the sample's high byte
      v = v < 0 ? 0 : (v > 255 ? 255 : v);
      frames[2 * i] = frames[2 * i + 1] = (uint16_t)v << 8;
    }
    size_t written;
    i2s_write(I2S_NUM_0, frames, sizeof(frames), &written, portMAX_DELAY);  // waits for DMA room
  }
}

void beginDac() {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
  cfg.sample_rate = DAC_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
  cfg.intr_alloc_flags = 0;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = DAC_FRAMES;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = false;  // the task keeps feeding mid-scale silence instead
  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) {
    Serial.println("[sound] I2S DAC install failed; onboard speaker disabled");
    return;
  }
  // NOT i2s_set_pin(NULL): that enables both DAC channels and would take GPIO 25 (touch clock).
  i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);  // DAC channel 2 = GPIO 26 only
  xTaskCreatePinnedToCore(dacTask, "dac", 3072, nullptr, 2, nullptr, 1);
  dacReady = true;
}

bool playOnboard(const uint16_t* freqs, const uint16_t* durs, size_t n) {
  if (!dacReady || n == 0) return false;
  if (n > MAX_NOTES) n = MAX_NOTES;
  portENTER_CRITICAL(&dacLock);
  memcpy(reqFreq, freqs, n * sizeof(uint16_t));
  memcpy(reqDur, durs, n * sizeof(uint16_t));
  reqCount = n;
  reqSeq = reqSeq + 1;
  portEXIT_CRITICAL(&dacLock);
  return true;
}

// Bluetooth speaker if connected, otherwise the onboard speaker connector (silent if nothing
// is plugged in). Neither blocks: both are synthesised by background tasks.
void play(const uint16_t* notes, size_t n, uint16_t ms) {
  uint16_t durs[MAX_NOTES];
  for (size_t i = 0; i < n && i < MAX_NOTES; i++) durs[i] = (i == n - 1) ? ms * 4 : ms + 60;
  if (bt::playNotes(notes, durs, n)) {
    Serial.println("[sound] -> bluetooth");
  } else if (playOnboard(notes, durs, n)) {
    Serial.println("[sound] -> onboard speaker");
  }
}

void applyGain(uint8_t level) {
  float g = gainFor(level);
  bt::setGain(g);
  dacGain = g;
}
}  // namespace

namespace sound {
void begin() {
  int saved = settings::get(settings::VOLUME, String(DEFAULT_LEVEL).c_str()).toInt();
  currentLevel = (saved >= 0 && saved <= MAX_LEVEL) ? saved : DEFAULT_LEVEL;
  applyGain(currentLevel);
  beginDac();
}

uint8_t level() { return currentLevel; }

void setLevel(uint8_t lvl, bool save) {
  if (lvl > MAX_LEVEL) lvl = MAX_LEVEL;
  currentLevel = lvl;
  applyGain(lvl);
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
