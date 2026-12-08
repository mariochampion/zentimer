#pragma once
#include <Arduino.h>

// Bluetooth (A2DP) speaker: pick one on the device, remember it, reconnect on boot.
//
// Two modes, decided at boot:
//  - a speaker is saved  -> keep reconnecting to it
//  - nothing saved       -> radio stays off until the picker opens, then scans
// Changing speaker clears the saved one and restarts the board straight into the picker
// (the library can't switch from "reconnect" back to "scan" without a restart).
namespace bt {

struct Device {
  char name[32];
  uint8_t addr[6];
  int rssi;
};

enum class Status { Off, Scanning, Connecting, Connected };

void begin();              // call in setup(); starts reconnecting if a speaker is saved
bool pickerRequested();    // true once after a "change speaker" restart

void startScan();          // nothing saved: turn the radio on and scan (no-op if already on)
size_t devices(Device* out, size_t max);  // snapshot of what the scan has found so far
uint32_t devicesVersion(); // changes whenever the found list changes
void choose(const Device& d);  // connect to this one (and save it once connected)

void changeSpeaker();      // forget the saved speaker and restart into the picker

Status status();
bool hasSaved();
String savedName();        // saved (or chosen) speaker's name, "" if none

// Audio: queue a sequence of notes (Hz, ms). Plays only while connected.
bool playNotes(const uint16_t* freqs, const uint16_t* durs, size_t n);

// Peak amplitude of the synthesised chimes, 0..1. Takes effect on the next samples.
void setGain(float gain);

// Sample source for WAV chimes, called from the Bluetooth audio task: fill `out` with n mono
// 44.1 kHz samples (volume already applied) and return n, or return 0 when not playing a file.
void setPcmSource(int32_t (*source)(int16_t* out, int32_t n));
bool isConnected();

}  // namespace bt
