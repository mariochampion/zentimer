#include "sound.h"
#include <Arduino.h>
#include <driver/i2s.h>
#include <math.h>
#include <SD.h>
#include <freertos/stream_buffer.h>
#include "bt_speaker.h"
#include "config.h"
#include "sdcard.h"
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
volatile float dacGain = 0.32f;  // output gain for both the onboard DAC and WAV chimes
bool dacReady = false;

// ---------- WAV chimes from the microSD card ----------
// A reader task streams the file's samples (converted to mono) into a stream buffer; whichever
// output is playing pulls from it: Bluetooth at 44.1 kHz, the onboard DAC at 22.05 kHz. Files may be
// 44.1 or 22.05 kHz, so pull() repeats or averages samples to match. Volume is applied in pull().
enum class Target : uint8_t { None, Bluetooth, Dac };
constexpr size_t PCM_BUF_BYTES = 8192;  // ~93 ms at 44.1 kHz mono

StreamBufferHandle_t pcmBuf = nullptr;
TaskHandle_t readerTask = nullptr;
volatile Target pcmTarget = Target::None;
volatile bool readerBusy = false;
volatile bool readerEof = true;   // whole file has been pushed into the buffer
volatile bool stopReading = false;
volatile uint32_t pcmSeq = 0;     // bumped per file, so pull() resets its state
uint32_t fileRate = 44100;
String filePath;
uint32_t fileOffset = 0, fileBytes = 0;
uint16_t fileChannels = 1;

void readerLoop(void*) {
  static uint8_t raw[2048];
  static int16_t mono[1024];
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    readerBusy = true;
    File f = SD.open(filePath);
    if (f && f.seek(fileOffset)) {
      uint32_t left = fileBytes;
      size_t frameBytes = 2 * fileChannels;
      while (left > 0 && !stopReading) {
        size_t want = min((uint32_t)sizeof(raw), left);
        want -= want % frameBytes;
        if (want == 0) break;
        size_t got = f.read(raw, want);
        if (got < frameBytes) break;
        left -= got;
        size_t frames = got / frameBytes;
        const int16_t* s = (const int16_t*)raw;
        for (size_t i = 0; i < frames; i++) {
          mono[i] = fileChannels == 2 ? (int16_t)(((int32_t)s[2 * i] + s[2 * i + 1]) / 2) : s[i];
        }
        size_t bytes = frames * 2, sent = 0;
        while (sent < bytes && !stopReading) {
          sent += xStreamBufferSend(pcmBuf, (uint8_t*)mono + sent, bytes - sent, pdMS_TO_TICKS(50));
        }
      }
    } else {
      Serial.printf("[sound] can't read %s\n", filePath.c_str());
    }
    if (f) {
      Serial.printf("[sound] streamed %s (%lu of %lu bytes)%s\n", filePath.c_str(),
                    (unsigned long)(fileBytes - (f.position() >= fileOffset + fileBytes ? 0 : fileOffset + fileBytes - f.position())),
                    (unsigned long)fileBytes, stopReading ? ", stopped early" : "");
      f.close();
    }
    readerEof = true;
    readerBusy = false;
  }
}

// Fill `out` with n mono samples at outRate (44100 or 22050) from the stream, volume applied.
// Returns n while a file is playing (padding with silence if the reader falls behind), 0 when done.
int32_t pull(int16_t* out, int32_t n, uint32_t outRate) {
  static uint32_t seenSeq = 0;
  static int16_t cache[512];
  static size_t cacheLen = 0, cacheIdx = 0;
  static int16_t held = 0;
  static bool holdNext = false;
  if (seenSeq != pcmSeq) {
    seenSeq = pcmSeq;
    cacheLen = cacheIdx = 0;
    holdNext = false;
  }
  auto next = [&](int16_t& s) -> bool {
    if (cacheIdx >= cacheLen) {
      cacheLen = xStreamBufferReceive(pcmBuf, cache, sizeof(cache), 0) / 2;
      cacheIdx = 0;
      if (cacheLen == 0) return false;
    }
    s = cache[cacheIdx++];
    return true;
  };

  float g = dacGain;
  for (int32_t i = 0; i < n; i++) {
    int16_t a = 0, b = 0;
    int32_t v = 0;
    if (fileRate == outRate) {
      if (next(a)) v = a;
    } else if (fileRate > outRate) {  // 44.1k file -> 22.05k DAC: average pairs
      bool ok = next(a);
      if (ok && next(b)) v = ((int32_t)a + b) / 2;
      else if (ok) v = a;
    } else {  // 22.05k file -> 44.1k Bluetooth: each sample twice
      if (!holdNext) {
        if (next(a)) held = a;
        else held = 0;
      }
      v = held;
      holdNext = !holdNext;
    }
    v = (int32_t)(v * g);
    out[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
  }
  if (readerEof && cacheIdx >= cacheLen && xStreamBufferIsEmpty(pcmBuf)) {
    pcmTarget = Target::None;  // finished (the last chunk above was still output)
  }
  return n;
}

int32_t pullForBluetooth(int16_t* out, int32_t n) {
  if (pcmTarget != Target::Bluetooth) return 0;
  return pull(out, n, 44100);
}

void stopFile() {
  if (!readerTask) return;
  pcmTarget = Target::None;
  stopReading = true;
  for (int i = 0; i < 60 && readerBusy; i++) delay(5);  // let the reader notice and close the file
  stopReading = false;
  xStreamBufferReset(pcmBuf);
}

bool playFile(const sdcard::Chime& c) {
  if (!pcmBuf) {
    pcmBuf = xStreamBufferCreate(PCM_BUF_BYTES, 2);
    xTaskCreatePinnedToCore(readerLoop, "wavread", 4096, nullptr, 3, &readerTask, 1);
    bt::setPcmSource(pullForBluetooth);
  }
  if (!pcmBuf || !readerTask) return false;
  stopFile();
  filePath = String(CHIMES_DIR) + "/" + c.name;
  fileOffset = c.dataOffset;
  fileBytes = c.dataBytes;
  fileChannels = c.channels;
  fileRate = c.sampleRate;
  readerEof = false;
  pcmSeq = pcmSeq + 1;
  xTaskNotifyGive(readerTask);
  delay(20);  // let the reader get a head start so playback doesn't open on a gap
  pcmTarget = bt::isConnected() ? Target::Bluetooth : (dacReady ? Target::Dac : Target::None);
  Serial.printf("[sound] playing %s -> %s\n", c.name.c_str(),
                pcmTarget == Target::Bluetooth ? "bluetooth" : "onboard speaker");
  return pcmTarget != Target::None;
}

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
    if (pcmTarget == Target::Dac) {  // a WAV chime is playing: take samples from the file
      static int16_t pcm[DAC_FRAMES];
      pull(pcm, DAC_FRAMES, DAC_RATE);
      for (size_t i = 0; i < DAC_FRAMES; i++) {
        uint16_t u = (uint16_t)((int32_t)pcm[i] + 32768);  // signed -> unsigned; DAC uses the high byte
        frames[2 * i] = frames[2 * i + 1] = u & 0xFF00;
      }
      size_t written;
      i2s_write(I2S_NUM_0, frames, sizeof(frames), &written, portMAX_DELAY);
      continue;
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
  stopFile();  // a synth chime replaces any WAV still playing
  uint16_t durs[MAX_NOTES];
  for (size_t i = 0; i < n && i < MAX_NOTES; i++) durs[i] = (i == n - 1) ? ms * 4 : ms + 60;
  if (bt::playNotes(notes, durs, n)) {
    Serial.println("[sound] -> bluetooth");
  } else if (playOnboard(notes, durs, n)) {
    Serial.println("[sound] -> onboard speaker");
  }
}

// The chosen chime file ("" = built-in bell), if it's on the card and playable
const sdcard::Chime* chosenChime() {
  String name = settings::get(settings::CHIME);
  if (name.isEmpty()) return nullptr;
  for (const auto& c : sdcard::chimes())
    if (c.name == name && c.playable) return &c;
  return nullptr;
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
  Serial.println("[sound] focus done chime");
  const sdcard::Chime* c = chosenChime();
  if (c && playFile(*c)) return;
  static const uint16_t notes[] = {784, 988, 1175};  // G5 B5 D6, rising
  play(notes, 3, 180);
}

void breakDone() {
  Serial.println("[sound] break done chime");
  const sdcard::Chime* c = chosenChime();
  if (c && playFile(*c)) return;
  static const uint16_t notes[] = {1175, 988, 784};  // falling: back to work
  play(notes, 3, 180);
}

String chime() { return settings::get(settings::CHIME); }

void setChime(const String& fileName) {
  settings::set(settings::CHIME, fileName);
  Serial.printf("[sound] chime set to %s\n", fileName.isEmpty() ? "built-in bell" : fileName.c_str());
}

void preview(const String& fileName) {
  for (const auto& c : sdcard::chimes()) {
    if (c.name == fileName && c.playable) {
      playFile(c);
      return;
    }
  }
  static const uint16_t notes[] = {784, 988, 1175};  // the built-in bell
  play(notes, 3, 180);
}

void test() {
  static const uint16_t notes[] = {988};
  play(notes, 1, 180);
}
}  // namespace sound
