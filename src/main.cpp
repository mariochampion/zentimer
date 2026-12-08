// CYD focus timer: pick a focus length (15/25/45) and a break length (5/15), then Start.
// When focus ends you get 5 seconds to change the break length, then the break starts.
// Quotes during breaks, chimes over a Bluetooth speaker, quotes updatable from a URL.
#include <Arduino.h>
#include <SPI.h>

#include <initializer_list>
#include <vector>

#include "bt_speaker.h"
#include "config.h"
#include "keyboard.h"
#include "net.h"
#include "quotes.h"
#include "session_timer.h"
#include "sdcard.h"
#include "settings.h"
#include "sound.h"
#include "touch.h"
#include "ui.h"
#include "usb_transfer.h"

namespace {
enum class Screen { Menu, Session, Done, Settings, Speaker, Chimes, Quotes, Wifi, Keyboard };
enum class KbFor { QuotesUrl, WifiPassword };


SessionTimer timer;
Screen screen = Screen::Menu;
bool wasTouched = false;

// Chosen on the menu (indexes into FOCUS_MINUTES / BREAK_MINUTES), remembered in NVS
uint8_t focusChoice = 1;  // 25 min
uint8_t breakChoice = 0;  // 5 min

// Secret test mode: hold the 15 min focus button for 3 s and it becomes a 30-second focus.
// Not saved; a normal tap on any focus button (or a reboot) turns it off.
constexpr uint32_t QUICK_HOLD_MS = 3000;
constexpr uint32_t QUICK_FOCUS_MS = 30000;
bool quickFocus = false;
bool holdArmed = false;       // finger went down on the 15 button and hasn't left it
uint32_t holdStartedAt = 0;
uint32_t lastTouchAt = 0;     // to ride out brief touch dropouts while holding

// Break quotes: a new one every minute of break time; auto-fitted, paged only if very long
String currentQuote;
uint32_t quoteMinute = UINT32_MAX;  // which break minute the current quote belongs to
size_t quotePageCount = 1;
size_t shownQuotePage = SIZE_MAX;
// Hidden prev/next: tap the left or right half of the quote area during a break.
// History is per break (cleared when a break starts), capped so memory stays small.
constexpr size_t QUOTE_HISTORY_MAX = 30;
constexpr int16_t QUOTE_TAP_BOTTOM = 170;  // the area above the progress bar
std::vector<String> quoteHistory;
size_t quoteHistPos = 0;
uint32_t lastShownSecond = UINT32_MAX;

// "Good Joy!" screen after focus: break starts after this long unless changed
constexpr uint32_t DONE_COUNTDOWN_MS = 5000;
uint32_t doneStartedAt = 0;
int doneShownSeconds = -1;

// Menu, session and done-screen buttons
Button focusBtns[3];
Button breakBtns[2];  // menu and done screen share the same positions' look; see layoutButtons()
Button doneBreakBtns[2];
Button startBtn;
Button settingsBtn;  // small, top-right of the menu
Button backBtn;      // session: end it
Button pauseBtn;
bt::Status menuShownStatus = bt::Status::Off;

// Panel screens (Settings, Speaker, Quotes, Wi-Fi) share these
constexpr size_t MAX_ROWS = 4;
Button rows[MAX_ROWS];
size_t nRows = 0;
Button bottom[3];
size_t nBottom = 0;

// Speaker screen
bt::Device rowDevices[MAX_ROWS];
uint32_t shownDevicesVersion = UINT32_MAX;
bt::Status shownStatus = bt::Status::Off;
uint32_t lastSpeakerRedraw = 0;

// Quotes / Wi-Fi screens
String quotesMsg;
String wifiMsg;
net::Network nets[MAX_ROWS];
size_t nNets = 0;

// Wi-Fi setup boot: Bluetooth is held off until leaving the Wi-Fi screen
bool btDeferred = false;

// Keyboard
KbFor kbFor = KbFor::QuotesUrl;
String pendingSsid;

constexpr int16_t M = 8;  // margin/gap

void setLed(bool r, bool g, bool b) {
  digitalWrite(PIN_LED_R, !r);
  digitalWrite(PIN_LED_G, !g);
  digitalWrite(PIN_LED_B, !b);
}

// Bottom-row buttons of Settings-style screens: sage, dark text, spread evenly
void setBottom(std::initializer_list<const char*> labels) {
  nBottom = 0;
  int16_t n = labels.size();
  int16_t w = (320 - M * (n + 1)) / n;
  for (const char* l : labels) {
    bottom[nBottom] = ui::button(int16_t(M + nBottom * (w + M)), 200, w, 32, l, ui::SAGE, ui::TEXT_DARK, 4);
    nBottom++;
  }
}

// Full-width row i in a Settings sub-screen: grey = unselected, sage = selected (white text both).
// Rows start at y=58, or y=74 on screens whose status may take two lines.
constexpr int16_t ROWS_Y = 58, ROWS_Y_LOW = 74;
Button rowBtn(size_t i, const String& label, bool selected = false, int16_t y0 = ROWS_Y) {
  return ui::button(M, int16_t(y0 + i * 36), 304, 32, label, selected ? ui::SAGE : ui::NEUTRAL, TFT_WHITE, 2);
}

// Selected option = white text, others dark (same fill)
void markChoice(Button* btns, size_t n, size_t chosen) {
  for (size_t i = 0; i < n; i++) btns[i].textColor = i == chosen ? TFT_WHITE : ui::TEXT_DIM;
}

void layoutButtons() {
  int16_t w3 = (320 - M * 4) / 3;
  for (int i = 0; i < 3; i++) {
    focusBtns[i] = ui::button(int16_t(M + i * (w3 + M)), 30, w3, 84, String(FOCUS_MINUTES[i]), ui::GREEN,
                              ui::TEXT_DIM, 4, "min");
  }
  int16_t w2 = (320 - M * 3) / 2;
  for (int i = 0; i < 2; i++) {
    breakBtns[i] = ui::button(int16_t(M + i * (w2 + M)), 144, w2, 32, String(BREAK_MINUTES[i]), ui::SAGE,
                              ui::TEXT_DIM, 4, "min");
    doneBreakBtns[i] = breakBtns[i];  // same spot on the done screen
  }
  startBtn = ui::button(M, 200, 304, 32, "Start", ui::GOLD, ui::TEXT_DARK, 4);
  settingsBtn = ui::button(212, 2, 100, 24, "Settings", ui::NEUTRAL, TFT_WHITE, 2);
  backBtn = ui::button(M, 200, w2, 32, "Back", ui::SAGE, ui::TEXT_DARK, 4);
  pauseBtn = ui::button(int16_t(M * 2 + w2), 200, w2, 32, "Pause", ui::SAGE, ui::TEXT_DARK, 4);
}

void loadChoices() {
  int f = settings::get(settings::FOCUS_CHOICE, "1").toInt();
  int b = settings::get(settings::BREAK_CHOICE, "0").toInt();
  focusChoice = (f >= 0 && f < 3) ? f : 1;
  breakChoice = (b >= 0 && b < 2) ? b : 0;
}

// ---------- Menu ----------

void showMenu() {
  screen = Screen::Menu;
  setLed(false, false, false);
  markChoice(focusBtns, 3, focusChoice);
  markChoice(breakBtns, 2, breakChoice);
  ui::drawMenuLabels();
  for (auto& b : focusBtns) ui::drawButton(b);
  for (auto& b : breakBtns) ui::drawButton(b);
  ui::drawButton(startBtn);
  ui::drawButton(settingsBtn);
  menuShownStatus = bt::status();
  ui::drawBtIndicator(menuShownStatus == bt::Status::Connected);
}

// The 15 button reads "30 sec" while the secret test focus is on
void labelQuickFocus() {
  focusBtns[0].label = quickFocus ? "30" : String(FOCUS_MINUTES[0]);
  focusBtns[0].sub = quickFocus ? "sec" : "min";
}

void chooseFocus(uint8_t i) {
  focusChoice = i;
  quickFocus = false;
  labelQuickFocus();
  settings::set(settings::FOCUS_CHOICE, String(i));
  markChoice(focusBtns, 3, i);
  for (auto& b : focusBtns) ui::drawButton(b);
}

void enableQuickFocus() {
  quickFocus = true;
  labelQuickFocus();
  ui::drawButton(focusBtns[0]);
  Serial.println("[menu] test mode: focus is 30 seconds");
}

void chooseBreak(uint8_t i, Button* btns) {
  breakChoice = i;
  settings::set(settings::BREAK_CHOICE, String(i));
  markChoice(btns, 2, i);
  for (int k = 0; k < 2; k++) ui::drawButton(btns[k]);
}

// ---------- Settings ----------

void showSettings() {
  screen = Screen::Settings;
  setLed(false, false, false);
  // Row 1: Speaker | Chimes (half width each); then Quotes and Wi-Fi full width.
  // rows[] index: 0 Speaker, 1 Chimes, 2 Quotes, 3 Wi-Fi
  int16_t half = (320 - M * 3) / 2;
  nRows = 0;
  rows[nRows++] = ui::button(M, ROWS_Y_LOW, half, 32, "Speaker", ui::SAGE, ui::TEXT_DARK, 4);
  rows[nRows++] = ui::button(int16_t(M * 2 + half), ROWS_Y_LOW, half, 32, "Chimes", ui::SAGE, ui::TEXT_DARK, 4);
  rows[nRows++] = ui::button(M, int16_t(ROWS_Y_LOW + 36), 304, 32, "Quotes", ui::SAGE, ui::TEXT_DARK, 4);
  rows[nRows++] = ui::button(M, int16_t(ROWS_Y_LOW + 72), 304, 32, "Wi-Fi", ui::SAGE, ui::TEXT_DARK, 4);
  setBottom({"Back"});

  String spk = bt::savedName();
  String ssid = settings::get(settings::WIFI_SSID);
  String status = "Speaker: " + (spk.isEmpty() ? String("none") : spk) + "\nWi-Fi: " +
                  (ssid.isEmpty() ? String("none") : ssid);
  ui::drawPanel("SETTINGS", status, ui::GREEN, rows, nRows, "", bottom, nBottom);
}

// ---------- Speaker ----------

void drawSpeakerScreen() {
  bt::Status st = bt::status();
  shownStatus = st;
  shownDevicesVersion = bt::devicesVersion();
  lastSpeakerRedraw = millis();

  String name = bt::savedName();
  String status;
  uint16_t statusColor = ui::LIGHT;
  switch (st) {
    case bt::Status::Off: status = "Bluetooth off"; break;
    case bt::Status::Scanning: status = "Scanning for speakers..."; break;
    case bt::Status::Connecting: status = "Connecting to " + name + "..."; break;
    case bt::Status::Connected:
      status = "Connected: " + name;
      statusColor = ui::GREEN;
      break;
  }

  // Layout: status, then device rows or a hint (y 58..142), then the volume control
  // (y 144..198, always shown), then Back / Test / Change (y 200).
  String hint;
  nRows = 0;
  if (!bt::hasSaved() && (st == bt::Status::Scanning || st == bt::Status::Connecting)) {
    // Picker: up to 3 found speakers (28px rows, to fit above the volume control);
    // the one being connected to is selected (sage)
    nRows = bt::devices(rowDevices, 3);
    for (size_t i = 0; i < nRows; i++) {
      rows[i] = ui::button(M, int16_t(58 + i * 30), 304, 28, rowDevices[i].name,
                           name == rowDevices[i].name ? ui::SAGE : ui::NEUTRAL, TFT_WHITE, 2);
    }
    if (nRows == 0) {
      hint = "Chimes play on the board's speaker. To use a Bluetooth speaker instead, put it in pairing "
             "mode and it will show up here (scans take ~10 s).";
    }
  } else if (st == bt::Status::Connecting) {
    hint = "Make sure the speaker is on and nearby. Retries every 10 s. Until then, chimes play on the board's speaker.";
  } else if (st == bt::Status::Connected) {
    hint = "Chimes play on this speaker. Its own volume buttons also apply.";
  } else {
    hint = "Chimes play on the board's speaker.";
  }

  if (bt::hasSaved()) setBottom({"Back", "Test", "Change"});
  else setBottom({"Back", "Test"});
  ui::drawPanel("SPEAKER", status, statusColor, rows, nRows, "", bottom, nBottom);
  if (nRows == 0) ui::drawSpeakerHint(hint);
  ui::drawVolume(sound::level(), sound::MAX_LEVEL);  // always: it also sets the onboard speaker's volume
}

// Volume control on the Speaker screen
bool volumeDragging = false;

void stepVolume(int delta) {
  int lvl = constrain((int)sound::level() + delta, 0, (int)sound::MAX_LEVEL);
  sound::setLevel(lvl);
  ui::drawVolume(lvl, sound::MAX_LEVEL);
  sound::test();
}

// Called every loop while a finger that started on the track is down; lifted -> save + ding
void updateVolumeDrag(bool touched, int16_t x) {
  if (screen != Screen::Speaker) {
    volumeDragging = false;
    return;
  }
  if (touched) {
    uint8_t lvl = ui::volumeLevelAt(x, sound::MAX_LEVEL);
    if (lvl != sound::level()) {
      sound::setLevel(lvl, false);
      ui::drawVolume(lvl, sound::MAX_LEVEL);
    }
  } else if (millis() - lastTouchAt > 150) {  // ride out brief touch dropouts
    volumeDragging = false;
    sound::setLevel(sound::level());  // save
    sound::test();
  }
}

void showSpeaker() {
  screen = Screen::Speaker;
  bt::startScan();  // only does something if no speaker is saved
  drawSpeakerScreen();
}

void updateSpeakerScreen() {
  // Redraw on change, at most once a second (a full redraw flickers)
  bool changed = bt::status() != shownStatus || bt::devicesVersion() != shownDevicesVersion;
  if (changed && millis() - lastSpeakerRedraw > 1000) drawSpeakerScreen();
}

// ---------- Chimes ----------
// Prev/next through "Built-in bell" + the playable WAVs in the SD card's /chimes folder.
// Landing on one plays it; Yes makes it the chime for the end of focus and of a break.

struct ChimeEntry {
  String file;   // "" = built-in bell
  String label;
  String length;
};
std::vector<ChimeEntry> chimeList;
size_t chimeIdx = 0;
String chimeMsg;

String chimeLabel(const String& file) {
  String s = file;
  if (s.endsWith(".wav") || s.endsWith(".WAV")) s.remove(s.length() - 4);
  s.replace('_', ' ');
  s.replace('-', ' ');
  return s;
}

void buildChimeList() {
  chimeList.clear();
  if (!sdcard::mounted()) return;
  chimeList.push_back({"", "Built-in bell", "about 1 s"});
  for (const auto& c : sdcard::chimes()) {
    if (!c.playable) continue;
    char len[16];
    snprintf(len, sizeof(len), "%.1f s", c.seconds());
    chimeList.push_back({c.name, chimeLabel(c.name), len});
  }
  if (chimeList.size() == 1) chimeList.clear();  // only the bell: no chimes found on the card
}

void drawChimeItem() {
  const ChimeEntry& e = chimeList[chimeIdx];
  bool current = e.file == sound::chime();
  ui::drawChimeCard(e.label, e.length, chimeIdx, chimeList.size(), current);
  bottom[1].textColor = current ? TFT_WHITE : ui::TEXT_DARK;  // Yes: white when it's the current chime
  ui::drawButton(bottom[1]);
}

void showChimes() {
  screen = Screen::Chimes;
  buildChimeList();
  if (chimeList.empty()) {
    setBottom({"Back"});
    ui::drawPanel("CHIMES", "No card or no chimes", ui::LIGHT, nullptr, 0, "", bottom, nBottom);
    ui::drawChimeMessage("No chimes found. Load 44kHz, 16-bit, mono .wav files into the microSD card's "
                         "chimes folder.");
    return;
  }
  // Start on the chime in use
  chimeIdx = 0;
  for (size_t i = 0; i < chimeList.size(); i++)
    if (chimeList[i].file == sound::chime()) chimeIdx = i;
  setBottom({"Back", "Yes"});
  String status = chimeMsg.isEmpty() ? String("Plays when focus or a break ends") : chimeMsg;
  ui::drawPanel("CHIMES", status, chimeMsg.isEmpty() ? ui::LIGHT : ui::GREEN, nullptr, 0, "", bottom, nBottom);
  ui::drawButton(ui::chimePrevBtn());
  ui::drawButton(ui::chimeNextBtn());
  drawChimeItem();
}

void stepChime(int delta) {
  if (chimeList.empty()) return;
  chimeIdx = (chimeIdx + chimeList.size() + delta) % chimeList.size();
  drawChimeItem();
  sound::preview(chimeList[chimeIdx].file);
}

void chooseChime() {
  if (chimeList.empty()) return;
  const ChimeEntry& e = chimeList[chimeIdx];
  sound::setChime(e.file);
  chimeMsg = "Chime: " + e.label;
  showChimes();
}

// ---------- Quotes ----------

String quotesInUse() {
  quotes::Source s = quotes::source();
  String name = quotes::displayName(s, settings::get(settings::QUOTES_URL));
  return "Using " + String(s == quotes::Source::Online ? "online" : "local") + " file '" + name +
         "' with " + String(quotes::count()) + " quotes";
}

void showQuotes() {
  screen = Screen::Quotes;
  bool online = quotes::source() == quotes::Source::Online;
  String status = quotesMsg.isEmpty() ? quotesInUse() : quotesMsg;
  uint16_t color = quotesMsg.isEmpty() ? ui::LIGHT : ui::GREEN;

  nRows = 0;
  rows[nRows++] = rowBtn(0, "Update local file", !online, ROWS_Y_LOW);  // the active source is selected
  rows[nRows++] = rowBtn(1, "Update from URL", online, ROWS_Y_LOW);
  rows[nRows++] = rowBtn(2, "Edit URL", false, ROWS_Y_LOW);
  setBottom({"Back"});

  String url = settings::get(settings::QUOTES_URL);
  String hint = "URL: " + (url.isEmpty() ? String("(not set)") : url);
  ui::drawPanel("QUOTES", status, color, rows, nRows, hint, bottom, nBottom);
}

// Fetch break-quotes.txt from the computer over USB (scripts/quotes_bridge.py answers)
void updateLocalFromComputer() {
  ui::drawBusy("Updating quotes", String("Asking the computer for ") + quotes::LOCAL_NAME + "...");
  String msg;
  bool ok = usb::requestFile(quotes::LOCAL_NAME, quotes::INCOMING_TMP, QUOTES_MAX_DOWNLOAD, msg) &&
            quotes::install(quotes::Source::Local, msg);
  if (ok) {
    settings::set(settings::QUOTES_SOURCE, "local");
    msg = "Updated! " + quotesInUse();
  }
  Serial.printf("[quotes] local update: %s\n", msg.c_str());
  quotesMsg = msg;
  showQuotes();
}

// The actual download. Only run with Bluetooth off: HTTPS needs ~45KB in one block, and with
// Bluetooth + Wi-Fi up there's only ~27KB (and shutting Wi-Fi down beside Bluetooth leaks memory).
void downloadQuotes() {
  String url = settings::get(settings::QUOTES_URL);
  String ssid = settings::get(settings::WIFI_SSID);
  ui::drawBusy("Updating quotes", "Connecting to " + ssid + "...");
  if (!net::connect(ssid, settings::get(settings::WIFI_PASS))) {
    quotesMsg = "Couldn't connect to " + ssid;
    return showQuotes();
  }
  ui::drawBusy("Updating quotes", "Downloading " + url);
  String msg;
  bool ok = net::download(url, quotes::INCOMING_TMP, QUOTES_MAX_DOWNLOAD, msg);
  net::off();
  if (ok) {
    ok = quotes::install(quotes::Source::Online, msg);
    if (ok) {
      settings::set(settings::QUOTES_SOURCE, "online");
      msg = "Updated! " + quotesInUse();
    }
  }
  Serial.printf("[quotes] update: %s\n", msg.c_str());
  quotesMsg = msg;
  showQuotes();
}

void updateQuotesFromUrl() {
  if (settings::get(settings::QUOTES_URL).isEmpty()) { quotesMsg = "Set a URL first (Edit URL)"; return showQuotes(); }
  if (settings::get(settings::WIFI_SSID).isEmpty()) { quotesMsg = "Set up Wi-Fi first (Settings > Wi-Fi)"; return showQuotes(); }

  if (bt::status() == bt::Status::Off) return downloadQuotes();

  // Bluetooth is using the memory HTTPS needs: restart without it, download, then start it.
  settings::set(settings::DOWNLOAD_PENDING, "1");
  ui::drawBusy("Updating quotes", "Restarting with Bluetooth paused to make room for the download...");
  Serial.println("[quotes] restarting into download mode");
  delay(300);
  ESP.restart();
}

// ---------- Wi-Fi ----------

void showWifi() {
  screen = Screen::Wifi;
  String ssid = settings::get(settings::WIFI_SSID);
  String status = !wifiMsg.isEmpty() ? wifiMsg
                  : ssid.isEmpty()   ? String("No network saved")
                                     : "Saved: " + ssid;

  nRows = nNets;
  for (size_t i = 0; i < nNets; i++) {
    rows[i] = rowBtn(i, String(nets[i].ssid) + (nets[i].open ? "  (open)" : ""), ssid == nets[i].ssid);
  }
  String hint = nNets ? "" : "Tap Scan to look for networks. Wi-Fi is only switched on to update quotes.";
  if (ssid.isEmpty()) setBottom({"Back", "Scan"});
  else setBottom({"Back", "Scan", "Forget"});
  ui::drawPanel("WI-FI", status, ui::GREEN, rows, nRows, hint, bottom, nBottom);
}

// Settings > Wi-Fi. Scanning and joining beside Bluetooth leaks memory when Wi-Fi shuts down,
// so if Bluetooth is on, restart and open this screen before Bluetooth starts.
void openWifi() {
  wifiMsg = "";
  nNets = 0;
  if (bt::status() == bt::Status::Off) return showWifi();
  settings::set(settings::WIFI_SETUP_PENDING, "1");
  ui::drawBusy("Wi-Fi", "Restarting with Bluetooth paused for Wi-Fi setup...");
  Serial.println("[wifi] restarting into Wi-Fi setup mode");
  delay(300);
  ESP.restart();
}

// Leaving the Wi-Fi screen. If this boot held Bluetooth off, restart cleanly instead of starting
// it here: the Wi-Fi driver keeps ~20KB even when off, which Bluetooth would then go without.
void closeWifi() {
  if (!btDeferred) return showSettings();
  settings::set(settings::BOOT_SCREEN, "settings");
  ui::drawBusy("Wi-Fi", "Restarting to bring Bluetooth back...");
  Serial.println("[wifi] leaving Wi-Fi setup mode, restarting");
  delay(300);
  ESP.restart();
}

void scanWifi() {
  ui::drawBusy("Wi-Fi", "Scanning for networks...");
  nNets = net::scan(nets, MAX_ROWS);
  wifiMsg = nNets ? "Tap a network to join" : "No networks found";
  showWifi();
}

void joinWifi(const String& ssid, const String& pass) {
  ui::drawBusy("Wi-Fi", "Connecting to " + ssid + "...");
  bool ok = net::connect(ssid, pass);
  net::off();
  if (ok) {
    settings::set(settings::WIFI_SSID, ssid);
    settings::set(settings::WIFI_PASS, pass);
    wifiMsg = "Saved " + ssid;
    nNets = 0;
  } else {
    wifiMsg = "Couldn't join " + ssid + " (password?)";
  }
  showWifi();
}

// ---------- Keyboard ----------

void openKeyboard(KbFor purpose) {
  kbFor = purpose;
  screen = Screen::Keyboard;
  if (purpose == KbFor::QuotesUrl) {
    String url = settings::get(settings::QUOTES_URL);
    kb::open("Quotes URL", url.isEmpty() ? String("https://") : url, false, 200);
  } else {
    kb::open("Password for " + pendingSsid, "", true, 64);
  }
}

void keyboardDone(bool ok) {
  if (kbFor == KbFor::QuotesUrl) {
    if (ok) {
      String url = kb::text();
      url.trim();
      settings::set(settings::QUOTES_URL, url);
      quotesMsg = "URL saved";
    }
    showQuotes();
  } else {
    if (ok) joinWifi(pendingSsid, kb::text());
    else showWifi();
  }
}

// ---------- Sessions ----------

// Driven by elapsed break time, so pausing freezes both the quote and its page
void setQuote(const String& q) {
  currentQuote = q;
  quotePageCount = ui::quotePages(currentQuote);
  shownQuotePage = SIZE_MAX;  // updateBreakQuote() draws it on its next pass
}

// Next quote: forward through history if we stepped back, otherwise a fresh random one
void nextQuote() {
  if (quoteHistPos + 1 < quoteHistory.size()) {
    quoteHistPos++;
  } else {
    String q = quotes::pick();
    if (!q.startsWith("\"")) q = "\"" + q + "\"";
    quoteHistory.push_back(q);
    if (quoteHistory.size() > QUOTE_HISTORY_MAX) quoteHistory.erase(quoteHistory.begin());
    quoteHistPos = quoteHistory.size() - 1;
  }
  setQuote(quoteHistory[quoteHistPos]);
}

void prevQuote() {
  if (quoteHistPos == 0) return;  // already at the oldest
  quoteHistPos--;
  setQuote(quoteHistory[quoteHistPos]);
}

void updateBreakQuote() {
  uint32_t elapsed = timer.totalMs() - timer.remainingMs();
  uint32_t minute = elapsed / MINUTE_MS;
  if (minute != quoteMinute) {
    quoteMinute = minute;
    nextQuote();
  }
  size_t page = (uint64_t)(elapsed % MINUTE_MS) * quotePageCount / MINUTE_MS;
  if (page != shownQuotePage) {
    shownQuotePage = page;
    ui::drawQuotePage(currentQuote, page);
    Serial.printf("[quote] minute %lu, page %u/%u: %.40s...\n", (unsigned long)minute + 1,
                  (unsigned)page + 1, (unsigned)quotePageCount, currentQuote.c_str());
  }
}

void startSession(Mode mode, uint32_t durationMs) {
  timer.startMs(mode, durationMs);
  screen = Screen::Session;
  pauseBtn.label = "Pause";
  pauseBtn.textColor = ui::TEXT_DARK;
  ui::drawSession(mode, backBtn, pauseBtn);
  lastShownSecond = UINT32_MAX;  // force countdown redraw
  quoteMinute = UINT32_MAX;      // force a fresh quote (break only)
  quoteHistory.clear();
  quoteHistPos = 0;
  setLed(mode == Mode::Focus, mode == Mode::Break, false);
  Serial.printf("[timer] start %s %lu s\n", mode == Mode::Focus ? "focus" : "break",
                (unsigned long)(durationMs / 1000));
}

uint32_t minutesMs(uint8_t minutes) { return (uint32_t)minutes * MINUTE_MS; }

// Start on the menu: the chosen focus length, or 30 s in the secret test mode
void startFocus() {
  bool quick = focusChoice == 0 && quickFocus;
  // Block layout per length (canvas "Focus blocks" row): 15 min (and the 30 s test) = 14 edge tiles + big centre,
  // 25 min = 5x5, 45 min = 3x3. Each block is length / blocks.
  const ui::FocusLayout layouts[] = {ui::FocusLayout::Perimeter15, ui::FocusLayout::Grid5, ui::FocusLayout::Grid3};
  ui::setFocusLayout(layouts[focusChoice], quick ? String("30s") : String(FOCUS_MINUTES[focusChoice]));
  startSession(Mode::Focus, quick ? QUICK_FOCUS_MS : minutesMs(FOCUS_MINUTES[focusChoice]));
}

void startBreak() { startSession(Mode::Break, minutesMs(BREAK_MINUTES[breakChoice])); }

void togglePause() {
  if (timer.isRunning()) {
    timer.pause();
    pauseBtn.label = "Resume";
    pauseBtn.textColor = TFT_WHITE;  // "selected" while paused
    setLed(false, false, true);
    Serial.println("[timer] paused");
  } else {
    timer.resume();
    pauseBtn.label = "Pause";
    pauseBtn.textColor = ui::TEXT_DARK;
    setLed(timer.mode() == Mode::Focus, timer.mode() == Mode::Break, false);
    Serial.println("[timer] resumed");
  }
  ui::drawButton(pauseBtn);
  lastShownSecond = UINT32_MAX;  // redraw countdown and bar in paused/unpaused colour
}

// Focus done: "Good Joy!" with the break choice; the break starts by itself after 5 s
void showDone() {
  screen = Screen::Done;
  doneStartedAt = millis();
  doneShownSeconds = -1;
  markChoice(doneBreakBtns, 2, breakChoice);
  ui::drawDone();
  for (auto& b : doneBreakBtns) ui::drawButton(b);
  setLed(true, true, true);
}

void updateDone() {
  uint32_t elapsed = millis() - doneStartedAt;
  if (elapsed >= DONE_COUNTDOWN_MS) return startBreak();
  int secs = (DONE_COUNTDOWN_MS - elapsed + 999) / 1000;
  if (secs != doneShownSeconds) {
    doneShownSeconds = secs;
    ui::drawDoneCountdown(secs);
  }
}

void finishSession() {
  Mode finished = timer.mode();
  Serial.printf("[timer] %s finished\n", finished == Mode::Focus ? "focus" : "break");
  if (finished == Mode::Focus) {
    // Let the centre block fill (and its number turn white) before moving on
    ui::drawCountdown(0, timer.totalMs(), Mode::Focus, false);
    delay(800);
    showDone();
    sound::focusDone();
  } else {
    sound::breakDone();
    showMenu();  // ready for the next focus
  }
}

// ---------- Input ----------

bool hitRow(int16_t x, int16_t y, size_t& index) {
  for (size_t i = 0; i < nRows; i++)
    if (ui::hit(rows[i], x, y)) { index = i; return true; }
  return false;
}

bool hitBottom(int16_t x, int16_t y, size_t index) {
  return index < nBottom && ui::hit(bottom[index], x, y);
}

void onTap(int16_t x, int16_t y) {
  size_t i;
  switch (screen) {
    case Screen::Menu:
      if (ui::hit(settingsBtn, x, y)) return showSettings();
      for (int k = 0; k < 3; k++) {
        if (!ui::hit(focusBtns[k], x, y)) continue;
        chooseFocus(k);
        if (k == 0) {  // keep holding for 3 s -> secret 30-second test focus
          holdArmed = true;
          holdStartedAt = millis();
        }
        return;
      }
      for (int k = 0; k < 2; k++)
        if (ui::hit(breakBtns[k], x, y)) return chooseBreak(k, breakBtns);
      if (ui::hit(startBtn, x, y)) {
        ui::flash(startBtn);
        return startFocus();
      }
      break;

    case Screen::Session:
      if (ui::hit(pauseBtn, x, y)) return togglePause();
      if (ui::hit(backBtn, x, y)) {
        timer.stop();
        Serial.println("[timer] stopped");
        return showMenu();
      }
      // Hidden: during a break, left half of the quote = previous, right half = next
      if (timer.mode() == Mode::Break && y < QUOTE_TAP_BOTTOM) {
        if (x < 160) prevQuote();
        else nextQuote();
        Serial.printf("[quote] %s (%u of %u seen)\n", x < 160 ? "previous" : "next",
                      (unsigned)quoteHistPos + 1, (unsigned)quoteHistory.size());
        return updateBreakQuote();  // draw it now
      }
      break;

    case Screen::Done:
      for (int k = 0; k < 2; k++)
        if (ui::hit(doneBreakBtns[k], x, y)) return chooseBreak(k, doneBreakBtns);
      break;

    case Screen::Settings:
      if (hitBottom(x, y, 0)) return showMenu();
      if (hitRow(x, y, i)) {
        ui::flash(rows[i]);
        if (i == 0) return showSpeaker();
        if (i == 1) return showChimes();
        if (i == 2) { quotesMsg = ""; return showQuotes(); }
        if (i == 3) return openWifi();
      }
      break;

    case Screen::Speaker:
      if (hitBottom(x, y, 0)) return showSettings();
      if (hitBottom(x, y, 1)) { ui::flash(bottom[1]); return sound::test(); }  // Bluetooth or onboard
      // Volume control: always active (Bluetooth if connected, otherwise the onboard speaker)
      if (ui::hit(ui::volumeMinusBtn(), x, y)) { ui::flash(ui::volumeMinusBtn()); return stepVolume(-1); }
      if (ui::hit(ui::volumePlusBtn(), x, y)) { ui::flash(ui::volumePlusBtn()); return stepVolume(+1); }
      if (ui::volumeTrackHit(x, y)) {
        volumeDragging = true;
        return updateVolumeDrag(true, x);
      }
      if (bt::hasSaved()) {
        if (hitBottom(x, y, 2)) return bt::changeSpeaker();  // restarts the board
      } else if (hitRow(x, y, i)) {
        bt::choose(rowDevices[i]);
        return drawSpeakerScreen();  // the pick shows as selected while it connects
      }
      break;

    case Screen::Chimes:
      if (hitBottom(x, y, 0)) { chimeMsg = ""; return showSettings(); }
      if (chimeList.empty()) break;
      if (hitBottom(x, y, 1)) { ui::flash(bottom[1]); return chooseChime(); }
      if (ui::hit(ui::chimePrevBtn(), x, y)) { ui::flash(ui::chimePrevBtn()); return stepChime(-1); }
      if (ui::hit(ui::chimeNextBtn(), x, y)) { ui::flash(ui::chimeNextBtn()); return stepChime(+1); }
      if (ui::chimeCardHit(x, y)) return sound::preview(chimeList[chimeIdx].file);  // play it again
      break;

    case Screen::Quotes:
      if (hitBottom(x, y, 0)) return showSettings();
      if (hitRow(x, y, i)) {
        if (i == 0) return updateLocalFromComputer();
        if (i == 1) return updateQuotesFromUrl();
        if (i == 2) return openKeyboard(KbFor::QuotesUrl);
      }
      break;

    case Screen::Wifi:
      if (hitBottom(x, y, 0)) return closeWifi();
      if (hitBottom(x, y, 1)) return scanWifi();
      if (hitBottom(x, y, 2)) {
        settings::remove(settings::WIFI_SSID);
        settings::remove(settings::WIFI_PASS);
        wifiMsg = "Forgot saved network";
        return showWifi();
      }
      if (hitRow(x, y, i)) {
        pendingSsid = nets[i].ssid;
        if (nets[i].open) return joinWifi(pendingSsid, "");
        return openKeyboard(KbFor::WifiPassword);
      }
      break;

    case Screen::Keyboard:
      switch (kb::tap(x, y)) {
        case kb::Result::Ok: return keyboardDone(true);
        case kb::Result::Cancel: return keyboardDone(false);
        case kb::Result::None: break;
      }
      break;
  }
}

// Developer commands over USB serial (one per line). Ignored during a session.
//   @@CMD:update-local   same as Settings > Quotes > Update local file
//   @@CMD:update-url     same as Settings > Quotes > Update from URL
//   @@CMD:wifi           open Settings > Wi-Fi;  then @@CMD:wifi-scan, @@CMD:wifi-rejoin
//                        (re-test the saved network), @@CMD:wifi-back
//   @@CMD:focus0/1/2     pick the 15 / 25 / 45 min focus on the menu
//   @@CMD:start          press Start on the menu (focus with the chosen length)
//   @@CMD:break          start the chosen break directly (from the menu)
//   @@CMD:quote-next / @@CMD:quote-prev   during a break, same as tapping right / left of the quote
//   @@CMD:speaker        open Settings > Speaker;  @@CMD:vol-up / @@CMD:vol-down press + / - there
//   @@CMD:sd             (re)mount the microSD card and list /chimes
//   @@CMD:chimes         open Settings > Chimes; @@CMD:chime-next / chime-prev / chime-yes there
//   @@CMD:chime-end      play the end-of-timer chime (the chosen one, or the bell)
//   @@CMD:heap           print free memory
void pollSerialCommands() {
  static String buf;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n') {
      if (c != '\r' && buf.length() < 64) buf += c;
      continue;
    }
    if (buf == "@@CMD:update-local" && screen != Screen::Session) updateLocalFromComputer();
    if (buf == "@@CMD:update-url" && screen != Screen::Session) updateQuotesFromUrl();
    if (buf == "@@CMD:wifi" && screen != Screen::Session) openWifi();
    if (buf == "@@CMD:wifi-scan" && screen == Screen::Wifi) scanWifi();
    if (buf == "@@CMD:wifi-rejoin" && screen == Screen::Wifi) {  // re-test the saved network
      String ssid = settings::get(settings::WIFI_SSID);
      if (!ssid.isEmpty()) joinWifi(ssid, settings::get(settings::WIFI_PASS));
    }
    if (buf == "@@CMD:wifi-back" && screen == Screen::Wifi) closeWifi();
    if (buf.startsWith("@@CMD:focus") && buf.length() == 12 && screen == Screen::Menu) {  // focus0/1/2
      int i = buf[11] - '0';
      if (i >= 0 && i < 3) chooseFocus(i);
    }
    if (buf == "@@CMD:start" && screen == Screen::Menu) startFocus();
    if (buf == "@@CMD:quick" && screen == Screen::Menu) { chooseFocus(0); enableQuickFocus(); }
    if (buf == "@@CMD:break" && screen == Screen::Menu) startBreak();
    if (buf == "@@CMD:speaker" && screen != Screen::Session) showSpeaker();
    bool volOk = screen == Screen::Speaker;
    if (buf == "@@CMD:vol-up" && volOk) stepVolume(+1);
    if (buf == "@@CMD:vol-down" && volOk) stepVolume(-1);
    bool inBreak = screen == Screen::Session && timer.mode() == Mode::Break;
    if (buf == "@@CMD:quote-next" && inBreak) { nextQuote(); updateBreakQuote(); }
    if (buf == "@@CMD:quote-prev" && inBreak) { prevQuote(); updateBreakQuote(); }
    if (buf == "@@CMD:sd") sdcard::rescan();
    if (buf == "@@CMD:chimes" && screen != Screen::Session) { chimeMsg = ""; showChimes(); }
    if (buf == "@@CMD:chime-next" && screen == Screen::Chimes) stepChime(+1);
    if (buf == "@@CMD:chime-prev" && screen == Screen::Chimes) stepChime(-1);
    if (buf == "@@CMD:chime-yes" && screen == Screen::Chimes) chooseChime();
    if (buf == "@@CMD:chime-end" && screen != Screen::Session) sound::focusDone();  // the end-of-timer chime
    if (buf == "@@CMD:heap") Serial.printf("[heap] free %u, largest block %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    buf = "";
  }
}

bool readTouch(int16_t& x, int16_t& y) {
  int16_t rx, ry;
  if (!touch::read(rx, ry)) return false;
  x = constrain(map(rx, TOUCH_X_MIN, TOUCH_X_MAX, 0, 320), 0, 319);
  y = constrain(map(ry, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, 240), 0, 239);
  return true;
}
}  // namespace

void setup() {
  Serial.setRxBufferSize(4096);  // room for incoming file chunks (must come before begin)
  Serial.begin(115200);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  setLed(false, false, false);

  ui::begin();
  touch::begin();     // bit-banged, so the VSPI controller is free for the SD card
  sdcard::begin();    // mounts the microSD (if present) and lists /chimes

  settings::begin();
  loadChoices();
  sound::begin();
  quotes::begin(settings::get(settings::QUOTES_SOURCE) == "online" ? quotes::Source::Online
                                                                   : quotes::Source::Local);
  layoutButtons();

  // Download mode: the previous boot restarted so the download can run before Bluetooth starts
  bool downloadBoot = settings::get(settings::DOWNLOAD_PENDING) == "1";
  if (downloadBoot) {
    settings::remove(settings::DOWNLOAD_PENDING);  // clear first, so a crash can't loop
    Serial.printf("[boot] download mode (free heap %u)\n", ESP.getFreeHeap());
    downloadQuotes();  // ends on the Quotes screen with the result
  }

  // Wi-Fi setup mode: open the Wi-Fi screen and hold Bluetooth off until Back
  bool wifiFlag = settings::get(settings::WIFI_SETUP_PENDING) == "1";
  if (wifiFlag) settings::remove(settings::WIFI_SETUP_PENDING);  // clear first, so a crash can't loop
  bool wifiBoot = wifiFlag && !downloadBoot;
  if (wifiBoot) {
    btDeferred = true;
    Serial.printf("[boot] Wi-Fi setup mode (free heap %u)\n", ESP.getFreeHeap());
    showWifi();
  } else {
    bt::begin();
  }

  bool toSettings = settings::get(settings::BOOT_SCREEN) == "settings";
  if (toSettings) settings::remove(settings::BOOT_SCREEN);

  if (downloadBoot || wifiBoot) {
    // stay on the Quotes / Wi-Fi screen
  } else if (bt::pickerRequested()) {
    showSpeaker();
  } else if (toSettings) {
    showSettings();
  } else {
    showMenu();
  }
  Serial.printf("[boot] focus timer ready (MINUTE_MS=%lu, free heap %u)\n",
                (unsigned long)MINUTE_MS, ESP.getFreeHeap());
}

void loop() {
  int16_t x, y;
  bool touched = readTouch(x, y);
  if (touched) lastTouchAt = millis();
  if (touched && !wasTouched) onTap(x, y);  // act once per press
  wasTouched = touched;
  pollSerialCommands();

  if (volumeDragging) updateVolumeDrag(touched, x);

  // Secret hold on the 15 min button: cancelled by sliding off it, lifting (allowing brief
  // touch-panel dropouts of up to 150 ms), or leaving the menu
  if (holdArmed) {
    bool slidOff = touched && !ui::hit(focusBtns[0], x, y);
    bool lifted = millis() - lastTouchAt > 150;
    if (screen != Screen::Menu || slidOff || lifted) {
      holdArmed = false;
    } else if (millis() - holdStartedAt >= QUICK_HOLD_MS) {
      holdArmed = false;
      enableQuickFocus();
    }
  }

  switch (screen) {
    case Screen::Session:
      if (timer.checkFinished()) {
        finishSession();
      } else {
        uint32_t rem = timer.remainingMs();
        uint32_t sec = (rem + 999) / 1000;
        if (sec != lastShownSecond) {
          lastShownSecond = sec;
          ui::drawCountdown(rem, timer.totalMs(), timer.mode(), timer.isPaused());
        }
        if (timer.mode() == Mode::Break) updateBreakQuote();
      }
      break;
    case Screen::Done:
      updateDone();
      break;
    case Screen::Speaker:
      updateSpeakerScreen();
      break;
    case Screen::Menu:
      if (bt::status() != menuShownStatus) {
        menuShownStatus = bt::status();
        ui::drawBtIndicator(menuShownStatus == bt::Status::Connected);
      }
      break;
    default:
      break;
  }
  delay(10);
}
