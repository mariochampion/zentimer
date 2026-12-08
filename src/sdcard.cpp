#include "sdcard.h"

#include <FS.h>
#include <SD.h>
#include <SPI.h>

#include <algorithm>

#include "config.h"

namespace {
SPIClass sdSPI(VSPI);
bool isMounted = false;
std::vector<sdcard::Chime> list;

uint16_t rd16(File& f) {
  uint8_t b[2] = {0, 0};
  f.read(b, 2);
  return b[0] | (b[1] << 8);
}
uint32_t rd32(File& f) {
  uint8_t b[4] = {0, 0, 0, 0};
  f.read(b, 4);
  return b[0] | (b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

// Walk the RIFF chunks for "fmt " and "data" (skips LIST/metadata chunks editors add)
bool readWavHeader(File& f, sdcard::Chime& c) {
  char tag[5] = {0};
  f.seek(0);
  if (f.read((uint8_t*)tag, 4) != 4 || strncmp(tag, "RIFF", 4) != 0) { c.problem = "not a RIFF file"; return false; }
  rd32(f);
  if (f.read((uint8_t*)tag, 4) != 4 || strncmp(tag, "WAVE", 4) != 0) { c.problem = "not a WAVE file"; return false; }
  bool haveFmt = false;
  while (f.available() >= 8) {
    f.read((uint8_t*)tag, 4);
    uint32_t size = rd32(f);
    uint32_t start = f.position();
    if (strncmp(tag, "fmt ", 4) == 0) {
      c.format = rd16(f);
      c.channels = rd16(f);
      c.sampleRate = rd32(f);
      rd32(f);  // byte rate
      rd16(f);  // block align
      c.bits = rd16(f);
      haveFmt = true;
    } else if (strncmp(tag, "data", 4) == 0) {
      c.dataOffset = start;
      c.dataBytes = size;
      if (!haveFmt) { c.problem = "data before fmt"; return false; }
      return true;
    }
    f.seek(start + size + (size & 1));  // chunks are word-aligned
  }
  c.problem = haveFmt ? "no data chunk" : "no fmt chunk";
  return false;
}

void check(sdcard::Chime& c) {
  if (!c.problem.isEmpty()) return;
  if (c.format != 1) c.problem = "not PCM (format " + String(c.format) + ")";
  else if (c.bits != 16) c.problem = String(c.bits) + "-bit (need 16)";
  else if (c.channels < 1 || c.channels > 2) c.problem = String(c.channels) + " channels";
  else if (c.sampleRate != 44100 && c.sampleRate != 22050) c.problem = String(c.sampleRate) + " Hz (need 44100 or 22050)";
  c.playable = c.problem.isEmpty();
}

void scan() {
  list.clear();
  File dir = SD.open(CHIMES_DIR);
  if (!dir || !dir.isDirectory()) {
    Serial.println("[sd] no " CHIMES_DIR " folder on the card");
    return;
  }
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    bool isWav = name.endsWith(".wav") || name.endsWith(".WAV");
    if (f.isDirectory() || !isWav || name.startsWith(".")) {  // skip macOS "._" resource files too
      f.close();
      continue;
    }
    sdcard::Chime c{};
    c.name = name;
    readWavHeader(f, c);
    check(c);
    f.close();
    list.push_back(c);
  }
  dir.close();
  std::sort(list.begin(), list.end(), [](const sdcard::Chime& a, const sdcard::Chime& b) { return a.name < b.name; });

  Serial.printf("[sd] %u WAV file(s) in " CHIMES_DIR "\n", (unsigned)list.size());
  for (auto& c : list) {
    if (c.playable) {
      Serial.printf("[sd]   %-28s %5lu Hz %2u-bit %s %5.2f s  ok\n", c.name.c_str(), (unsigned long)c.sampleRate,
                    c.bits, c.channels == 1 ? "mono  " : "stereo", c.seconds());
    } else {
      Serial.printf("[sd]   %-28s NOT PLAYABLE: %s\n", c.name.c_str(), c.problem.c_str());
    }
  }
}

bool mount() {
  sdSPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, sdSPI, SD_SPI_HZ)) {
    Serial.println("[sd] no card (or not FAT32)");
    return false;
  }
  const char* type = SD.cardType() == CARD_SDHC ? "SDHC" : SD.cardType() == CARD_SD ? "SD" : "other";
  Serial.printf("[sd] mounted %s card, %llu MB\n", type, SD.cardSize() / (1024ULL * 1024ULL));
  return true;
}
}  // namespace

namespace sdcard {

float Chime::seconds() const {
  uint32_t bytesPerSec = sampleRate * channels * (bits / 8);
  return bytesPerSec ? (float)dataBytes / bytesPerSec : 0;
}

bool begin() {
  isMounted = mount();
  if (isMounted) scan();
  return isMounted;
}

bool mounted() { return isMounted; }

const std::vector<Chime>& chimes() { return list; }

void rescan() {
  if (!isMounted) isMounted = mount();
  if (isMounted) scan();
}

}  // namespace sdcard
