#include "bt_speaker.h"

#include <BluetoothA2DPSource.h>
#include <Preferences.h>
#include <math.h>

namespace {
BluetoothA2DPSource a2dp;
Preferences prefs;

constexpr size_t MAX_DEVICES = 8;
constexpr float SAMPLE_RATE = 44100.0f;

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

// --- state shared with the Bluetooth task (guarded by `lock`) ---
bt::Device found[MAX_DEVICES];
size_t foundCount = 0;
volatile uint32_t foundVersion = 0;
uint8_t wantedAddr[6];
volatile bool haveWanted = false;
char wantedName[32] = "";

volatile bool radioOn = false;
volatile bool connected = false;
bool saved = false;
bool pickerFlag = false;

// --- synth state (written by loop under `lock`, read by the audio callback) ---
constexpr size_t MAX_NOTES = 8;
uint16_t noteFreq[MAX_NOTES];
uint16_t noteDur[MAX_NOTES];
size_t noteCount = 0;
volatile uint32_t requestSeq = 0;  // bumped for every new sequence
volatile float gain = 0.35f;       // peak amplitude, 0..1 (set from the volume level)

bool sameAddr(const uint8_t* a, const uint8_t* b) { return memcmp(a, b, 6) == 0; }

// Called by the library for each compatible (audio) device found while scanning.
// Returning true makes the library connect to it.
bool onDeviceFound(const char* name, esp_bd_addr_t addr, int rssi) {
  if (!name || !name[0]) return false;
  portENTER_CRITICAL(&lock);
  bool want = haveWanted && sameAddr(addr, wantedAddr);
  size_t i = 0;
  while (i < foundCount && !sameAddr(found[i].addr, addr)) i++;
  if (i == foundCount && foundCount < MAX_DEVICES) foundCount++;
  if (i < foundCount) {
    strlcpy(found[i].name, name, sizeof(found[i].name));
    memcpy(found[i].addr, addr, 6);
    found[i].rssi = rssi;
    foundVersion++;
  }
  portEXIT_CRITICAL(&lock);
  return want;
}

void onConnectionChanged(esp_a2d_connection_state_t state, void*) {
  bool now = state == ESP_A2D_CONNECTION_STATE_CONNECTED;
  connected = now;
  Serial.printf("[bt] connection state %d\n", (int)state);
  if (now && haveWanted && !saved) {
    // First successful connection to a picked speaker: remember it
    prefs.putBytes("addr", wantedAddr, 6);
    prefs.putString("name", wantedName);
    saved = true;
    Serial.printf("[bt] saved speaker '%s'\n", wantedName);
  }
}

// Audio callback (Bluetooth task): 44.1kHz stereo 16-bit. Bell-ish tones, else silence.
// Optional sample source (a WAV chime streaming from the SD card); takes priority over the synth
int32_t (*pcmSource)(int16_t* out, int32_t n) = nullptr;

int32_t fillAudio(Frame* frames, int32_t len) {
  if (pcmSource) {
    static int16_t mono[256];
    int32_t done = 0;
    while (done < len) {
      int32_t chunk = min((int32_t)256, len - done);
      if (pcmSource(mono, chunk) <= 0) break;  // not playing a file: fall through to the synth
      for (int32_t i = 0; i < chunk; i++) frames[done + i].channel1 = frames[done + i].channel2 = mono[i];
      done += chunk;
    }
    if (done > 0) {
      for (int32_t i = done; i < len; i++) frames[i].channel1 = frames[i].channel2 = 0;
      return len;
    }
  }

  static uint32_t playingSeq = 0;
  static size_t note = 0;
  static uint32_t sampleInNote = 0;
  static float phase = 0;
  static bool active = false;
  static uint16_t freqs[MAX_NOTES], durs[MAX_NOTES];
  static size_t count = 0;

  if (requestSeq != playingSeq) {  // a new sequence was queued
    portENTER_CRITICAL(&lock);
    playingSeq = requestSeq;
    count = noteCount;
    memcpy(freqs, noteFreq, sizeof(freqs));
    memcpy(durs, noteDur, sizeof(durs));
    portEXIT_CRITICAL(&lock);
    note = 0;
    sampleInNote = 0;
    phase = 0;
    active = count > 0;
  }

  for (int32_t i = 0; i < len; i++) {
    int16_t s = 0;
    if (active) {
      uint32_t noteSamples = (uint32_t)durs[note] * 44100UL / 1000UL;
      float t = sampleInNote / SAMPLE_RATE;
      float attack = fminf(1.0f, t / 0.005f);  // 5ms fade-in avoids clicks
      float env = attack * expf(-t * 4.0f);    // bell-like decay
      float v = sinf(phase) + 0.3f * sinf(2.0f * phase);
      s = (int16_t)(v * env * gain * 32767.0f / 1.3f);
      phase += 2.0f * (float)M_PI * freqs[note] / SAMPLE_RATE;
      if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
      if (++sampleInNote >= noteSamples) {
        sampleInNote = 0;
        phase = 0;
        if (++note >= count) active = false;
      }
    }
    frames[i].channel1 = s;
    frames[i].channel2 = s;
  }
  return len;
}

void startRadio(bool reconnectToSaved) {
  if (radioOn) return;
  a2dp.set_local_name("CYD Timer");
  a2dp.set_data_callback_in_frames(fillAudio);
  a2dp.set_on_connection_state_changed(onConnectionChanged);
  a2dp.set_ssid_callback(onDeviceFound);
  if (reconnectToSaved) {
    a2dp.set_auto_reconnect(wantedAddr);
  } else {
    a2dp.set_auto_reconnect(false);
  }
  a2dp.start();
  radioOn = true;
  Serial.printf("[bt] radio on (%s)\n", reconnectToSaved ? "reconnecting" : "scanning");
}
}  // namespace

namespace bt {

void begin() {
  prefs.begin("speaker", false);
  pickerFlag = prefs.getBool("picker", false);
  if (pickerFlag) prefs.remove("picker");

  if (prefs.isKey("addr") && prefs.getBytesLength("addr") == 6) {
    prefs.getBytes("addr", wantedAddr, 6);
    String n = prefs.getString("name", "");
    strlcpy(wantedName, n.c_str(), sizeof(wantedName));
    haveWanted = true;
    saved = true;
    Serial.printf("[bt] saved speaker '%s'\n", wantedName);
    startRadio(true);
  } else {
    Serial.println("[bt] no saved speaker");
  }
}

bool pickerRequested() {
  bool r = pickerFlag;
  pickerFlag = false;
  return r;
}

void startScan() {
  if (!saved) startRadio(false);
}

size_t devices(Device* out, size_t max) {
  portENTER_CRITICAL(&lock);
  size_t n = foundCount < max ? foundCount : max;
  memcpy(out, found, n * sizeof(Device));
  portEXIT_CRITICAL(&lock);
  return n;
}

uint32_t devicesVersion() { return foundVersion; }

void choose(const Device& d) {
  portENTER_CRITICAL(&lock);
  memcpy(wantedAddr, d.addr, 6);
  strlcpy(wantedName, d.name, sizeof(wantedName));
  haveWanted = true;
  portEXIT_CRITICAL(&lock);
  Serial.printf("[bt] chose '%s'\n", d.name);
  // Restart the current inquiry so the library sees the device again sooner;
  // when it does, onDeviceFound returns true and it connects.
  esp_bt_gap_cancel_discovery();
}

void changeSpeaker() {
  prefs.remove("addr");
  prefs.remove("name");
  prefs.putBool("picker", true);
  Serial.println("[bt] forgetting speaker, restarting into picker");
  delay(100);
  ESP.restart();
}

Status status() {
  if (!radioOn) return Status::Off;
  if (connected) return Status::Connected;
  if (haveWanted) return Status::Connecting;
  return Status::Scanning;
}

bool hasSaved() { return saved; }

String savedName() { return haveWanted ? String(wantedName) : String(); }

void setGain(float g) { gain = g < 0 ? 0 : (g > 1 ? 1 : g); }

void setPcmSource(int32_t (*source)(int16_t* out, int32_t n)) { pcmSource = source; }

bool isConnected() { return connected; }

bool playNotes(const uint16_t* freqs, const uint16_t* durs, size_t n) {
  if (!connected || n == 0) return false;
  if (n > MAX_NOTES) n = MAX_NOTES;
  portENTER_CRITICAL(&lock);
  memcpy(noteFreq, freqs, n * sizeof(uint16_t));
  memcpy(noteDur, durs, n * sizeof(uint16_t));
  noteCount = n;
  requestSeq = requestSeq + 1;
  portEXIT_CRITICAL(&lock);
  return true;
}

}  // namespace bt
