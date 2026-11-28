#include "ui.h"
#include "config.h"  // MINUTE_MS, for the per-minute break blocks

// GFX free fonts used here (FreeSans9pt7b, FreeMono12pt7b, FreeMonoBold24pt7b) come in through
// TFT_eSPI.h when LOAD_GFXFF is set; only the ones referenced end up in flash.
#include <vector>

namespace {
TFT_eSPI display;

constexpr int16_t W = 320;
constexpr int16_t H = 240;

// Progress bar, shared by focus and break screens
constexpr int16_t BAR_X = 10, BAR_Y = 173, BAR_W = 299, BAR_H = 10;
constexpr int16_t COUNTDOWN_Y = 100;  // centre of the big focus countdown (font 8, 75px)

// Quote box (break screen): left-aligned, centred vertically, auto-fitted
constexpr int16_t QUOTE_X = 12, QUOTE_Y = 8, QUOTE_W = 296, QUOTE_H = 140;

// A font is either a built-in TFT_eSPI font number or a GFX free font.
struct Font {
  uint8_t num;          // built-in font (used when gfx is null)
  const GFXfont* gfx;
  int16_t lineH;        // line spacing
};

// Quote sizes, largest first (design: 26 -> 14 px, line height ~1.25x)
const Font QUOTE_FONTS[] = {
    {4, nullptr, 28},            // ~26px
    {1, &FreeSans9pt7b, 22},     // ~18px
    {2, nullptr, 18},            // ~16px
};
constexpr size_t N_QUOTE_FONTS = sizeof(QUOTE_FONTS) / sizeof(QUOTE_FONTS[0]);

void useFont(const Font& f) {
  if (f.gfx) display.setFreeFont(f.gfx);
  else display.setTextFont(f.num);
}

// Always go back to plain built-in fonts after using a free font: while a free font is
// selected, built-in font 1 draws as that free font instead.
void resetFont() { display.setTextFont(1); }

// Greedy word wrap using the currently selected font
std::vector<String> wrapLines(const String& text, int16_t w) {
  std::vector<String> lines;
  String line, word;
  String src = text + " ";
  for (size_t i = 0; i < src.length(); i++) {
    char c = src[i];
    if (c != ' ') { word += c; continue; }
    if (word.isEmpty()) continue;
    String candidate = line.isEmpty() ? word : line + " " + word;
    if (display.textWidth(candidate) <= w) {
      line = candidate;
    } else {
      if (!line.isEmpty()) lines.push_back(line);
      line = word;
    }
    word = "";
  }
  if (!line.isEmpty()) lines.push_back(line);
  return lines;
}

// Word-wrap `text` into the box, centred. Tries font 2, falls back to font 1.
void drawWrapped(const String& text, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  const uint8_t fonts[] = {2, 1};
  for (uint8_t font : fonts) {
    display.setTextFont(font);
    int16_t lineH = display.fontHeight() + 2;
    int maxLines = max(1, h / lineH);
    std::vector<String> lines = wrapLines(text, w);

    bool fits = (int)lines.size() <= maxLines;
    if (!fits && font != fonts[sizeof(fonts) - 1]) continue;  // try smaller font
    if (!fits) {  // smallest font still too long: truncate
      lines.resize(maxLines);
      lines.back() += "...";
    }
    display.setTextColor(color, TFT_BLACK);
    display.setTextDatum(TC_DATUM);
    int16_t top = y + (h - (int16_t)lines.size() * lineH) / 2;
    for (size_t i = 0; i < lines.size(); i++) display.drawString(lines[i], x + w / 2, top + i * lineH);
    return;
  }
}

// Pick the largest quote font that fits the box; lines come back wrapped in that font
const Font& fitQuote(const String& quote, std::vector<String>& lines) {
  for (size_t i = 0; i < N_QUOTE_FONTS; i++) {
    useFont(QUOTE_FONTS[i]);
    lines = wrapLines(quote, QUOTE_W);
    if ((int16_t)lines.size() * QUOTE_FONTS[i].lineH <= QUOTE_H) return QUOTE_FONTS[i];
  }
  return QUOTE_FONTS[N_QUOTE_FONTS - 1];  // still too long: caller pages it
}

String formatMMSS(uint32_t ms) {
  uint32_t s = (ms + 999) / 1000;  // round up so it shows 00:01 until the very end
  char buf[8];
  snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
  return String(buf);
}
}  // namespace

namespace ui {
const uint16_t GOLD = 0xE5A3;
const uint16_t GREEN = 0x3ECE;
const uint16_t SAGE = 0x7D72;
const uint16_t TEXT_DARK = 0x1964;
const uint16_t TEXT_DIM = 0x3A89;
const uint16_t NEUTRAL = 0x4208;
const uint16_t LIGHT = 0xC618;
const uint16_t BT_BLUE = 0x2B3C;

Button button(int16_t x, int16_t y, int16_t w, int16_t h, const String& label, uint16_t fill,
              uint16_t textColor, uint8_t font, const String& sub) {
  return {x, y, w, h, label, sub, fill, font, textColor};
}

void begin() {
  display.init();
  display.setRotation(1);  // landscape, 320x240
  display.fillScreen(TFT_BLACK);
}

TFT_eSPI& tft() { return display; }

void drawButton(const Button& b) {
  display.fillRoundRect(b.x, b.y, b.w, b.h, 10, b.color);
  display.setTextColor(b.textColor, b.color);
  int16_t cx = b.x + b.w / 2, cy = b.y + b.h / 2;
  if (b.sub.isEmpty()) {
    display.setTextDatum(MC_DATUM);
    display.drawString(b.label, cx, cy, b.font);
  } else if (b.h >= 60) {  // tall: sub under the label
    display.setTextDatum(MC_DATUM);
    display.drawString(b.label, cx, cy - 8, b.font);
    display.drawString(b.sub, cx, cy + 16, 2);
  } else {  // short: "15 min" on one line, sub in the small font
    String sub = " " + b.sub;
    int16_t w1 = display.textWidth(b.label, b.font), w2 = display.textWidth(sub, 2);
    int16_t x0 = cx - (w1 + w2) / 2;
    display.setTextDatum(ML_DATUM);
    display.drawString(b.label, x0, cy, b.font);
    display.drawString(sub, x0 + w1, cy + 3, 2);
  }
}

bool hit(const Button& b, int16_t x, int16_t y) {
  return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

void flash(Button b) {
  uint16_t normal = b.textColor;
  b.textColor = TFT_WHITE;
  drawButton(b);
  delay(90);
  b.textColor = normal;
  drawButton(b);
}

void drawMenuLabels() {
  display.fillScreen(TFT_BLACK);
  display.setTextDatum(TL_DATUM);
  display.setTextColor(GOLD, TFT_BLACK);
  display.drawString("FOCUS", 10, 8, 2);
  display.drawString("BREAK", 10, 122, 2);
}

void drawSession(Mode mode, const Button& backBtn, const Button& pauseBtn) {
  display.fillScreen(TFT_BLACK);
  if (mode == Mode::Focus) {
    display.setTextDatum(TL_DATUM);
    display.setTextColor(GOLD, TFT_BLACK);
    display.drawString("FOCUS", 10, 8, 2);
  }
  // Focus: one continuous outlined bar. Break: per-minute blocks, drawn by drawCountdown().
  if (mode == Mode::Focus) display.drawRect(BAR_X, BAR_Y, BAR_W, BAR_H, LIGHT);
  drawButton(backBtn);
  drawButton(pauseBtn);
}

// Break bar: one block per minute across the bar area, each with a 1px outline. A block fills only
// once its whole minute has passed (design: 5 blocks with 5px gaps, 15 blocks with 3px gaps).
static void drawMinuteBlocks(uint32_t remainingMs, uint32_t totalMs, bool paused) {
  int blocks = max(1, (int)((totalMs + MINUTE_MS - 1) / MINUTE_MS));
  int gap = blocks <= 5 ? 5 : 3;
  int done = (totalMs - remainingMs) / MINUTE_MS;
  static int loggedDone = -1;
  if (done != loggedDone) {
    loggedDone = done;
    Serial.printf("[bar] %d of %d minute blocks filled\n", done, blocks);
  }
  // Spread the 299px evenly; block i spans [start(i), start(i+1) - gap)
  auto start = [&](int i) { return BAR_X + (int32_t)i * (BAR_W + gap) / blocks; };
  for (int i = 0; i < blocks; i++) {
    int16_t x0 = start(i), w = start(i + 1) - gap - x0;
    display.drawRect(x0, BAR_Y, w, BAR_H, LIGHT);
    uint16_t inside = i < done ? (paused ? NEUTRAL : SAGE) : TFT_BLACK;
    display.fillRect(x0 + 1, BAR_Y + 1, w - 2, BAR_H - 2, inside);
  }
}

void drawCountdown(uint32_t remainingMs, uint32_t totalMs, Mode mode, bool paused) {
  if (mode == Mode::Focus) {
    display.setTextColor(paused ? TEXT_DIM : GOLD, TFT_BLACK);
    display.setTextDatum(MC_DATUM);
    display.setTextPadding(display.textWidth("88:88", 8));
    display.drawString(formatMMSS(remainingMs), W / 2, COUNTDOWN_Y, 8);
    display.setTextPadding(0);
  } else {
    return drawMinuteBlocks(remainingMs, totalMs, paused);
  }
  // Focus bar fills smoothly with elapsed time (inside the 1px outline)
  int16_t inner = BAR_W - 2;
  int16_t filled = totalMs ? (int32_t)inner * (totalMs - remainingMs) / totalMs : 0;
  display.fillRect(BAR_X + 1, BAR_Y + 1, filled, BAR_H - 2, paused ? NEUTRAL : SAGE);
  display.fillRect(BAR_X + 1 + filled, BAR_Y + 1, inner - filled, BAR_H - 2, TFT_BLACK);
}

size_t quotePages(const String& quote) {
  std::vector<String> lines;
  const Font& f = fitQuote(quote, lines);
  resetFont();
  size_t per = max(1, QUOTE_H / f.lineH);
  return lines.empty() ? 1 : (lines.size() + per - 1) / per;
}

void drawQuotePage(const String& quote, size_t page) {
  std::vector<String> lines;
  const Font& f = fitQuote(quote, lines);  // leaves that font selected
  size_t per = max(1, QUOTE_H / f.lineH);
  size_t pages = lines.empty() ? 1 : (lines.size() + per - 1) / per;
  if (page >= pages) page = pages - 1;
  size_t first = page * per;
  size_t count = min(per, lines.size() - first);

  display.fillRect(0, QUOTE_Y, W, QUOTE_H + 20, TFT_BLACK);
  display.setTextColor(TFT_WHITE, TFT_BLACK);
  display.setTextDatum(TL_DATUM);
  int16_t top = QUOTE_Y + (QUOTE_H - (int16_t)count * f.lineH) / 2;
  for (size_t i = 0; i < count; i++) display.drawString(lines[first + i], QUOTE_X, top + i * f.lineH);
  resetFont();

  if (pages > 1) {
    display.setTextDatum(BR_DATUM);
    display.setTextColor(0x8C51, TFT_BLACK);  // #8A8A8A
    display.drawString(String(page + 1) + "/" + String(pages), QUOTE_X + QUOTE_W, 168, 2);
  }
}

void drawDone() {
  display.fillScreen(TFT_BLACK);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(GOLD, TFT_BLACK);
  display.setFreeFont(&FreeMonoBold24pt7b);
  display.drawString("Good Joy!", W / 2, 56);
  display.setFreeFont(&FreeMono12pt7b);
  display.drawString("you get a break!", W / 2, 102);
  resetFont();
}

void drawDoneCountdown(int seconds) {
  display.fillRect(0, 186, W, 40, TFT_BLACK);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(LIGHT, TFT_BLACK);
  String s = "starting in " + String(seconds) + (seconds == 1 ? " second..." : " seconds...");
  display.drawString(s, W / 2, 208, 2);
}

void drawPanel(const String& title, const String& status, uint16_t statusColor,
               const Button* rows, size_t nRows, const String& hint,
               const Button* bottom, size_t nBottom) {
  display.fillScreen(TFT_BLACK);
  display.setTextDatum(TL_DATUM);
  display.setTextColor(GOLD, TFT_BLACK);
  display.drawString(title, 12, 8, 4);

  display.setTextColor(statusColor, TFT_BLACK);
  int nl = status.indexOf('\n');
  if (nl >= 0) {
    display.drawString(status.substring(0, nl), 12, 36, 2);
    display.drawString(status.substring(nl + 1), 12, 53, 2);
  } else if (display.textWidth(status, 2) <= 296) {
    display.drawString(status, 12, 38, 2);
  } else {
    // Two lines: break at the last space that keeps line 1 within the width
    int cut = status.length();
    while (cut > 0 && (status[cut - 1] != ' ' || display.textWidth(status.substring(0, cut - 1), 2) > 296)) cut--;
    if (cut == 0) cut = status.length() / 2;
    display.drawString(status.substring(0, cut), 12, 36, 2);
    display.drawString(status.substring(cut), 12, 53, 2);  // screens with long status start rows at y=74
  }

  for (size_t i = 0; i < nRows; i++) drawButton(rows[i]);
  if (!hint.isEmpty()) {
    int16_t top = nRows ? rows[nRows - 1].y + rows[nRows - 1].h + 4 : 60;
    if (top < 196) drawWrapped(hint, 12, top, 296, 198 - top, LIGHT);
  }
  for (size_t i = 0; i < nBottom; i++) drawButton(bottom[i]);
}

// --- Volume control: row y 60..124 on the Speaker screen ---
namespace {
constexpr int16_t VOL_LABEL_Y = 66;
constexpr int16_t VOL_BTN_Y = 88, VOL_BTN_H = 32, VOL_BTN_W = 44;
constexpr int16_t VOL_TRACK_X = 66, VOL_TRACK_W = 188, VOL_TRACK_Y = 98, VOL_TRACK_H = 12;
constexpr int16_t VOL_HIT_X0 = 56, VOL_HIT_X1 = 264, VOL_HIT_Y0 = 82, VOL_HIT_Y1 = 126;  // generous for fingers
constexpr int16_t KNOB_W = 10, KNOB_H = 28;
}  // namespace

Button volumeMinusBtn() { return button(8, VOL_BTN_Y, VOL_BTN_W, VOL_BTN_H, "-", SAGE, TEXT_DARK, 4); }
Button volumePlusBtn() { return button(320 - 8 - VOL_BTN_W, VOL_BTN_Y, VOL_BTN_W, VOL_BTN_H, "+", SAGE, TEXT_DARK, 4); }

bool volumeTrackHit(int16_t x, int16_t y) {
  return x >= VOL_HIT_X0 && x < VOL_HIT_X1 && y >= VOL_HIT_Y0 && y < VOL_HIT_Y1;
}

uint8_t volumeLevelAt(int16_t x, uint8_t maxLevel) {
  int32_t rel = constrain(x - VOL_TRACK_X, 0, VOL_TRACK_W);
  return (rel * maxLevel + VOL_TRACK_W / 2) / VOL_TRACK_W;  // nearest step
}

void drawVolume(uint8_t level, uint8_t maxLevel) {
  display.fillRect(0, 60, W, 66, TFT_BLACK);
  display.setTextDatum(TL_DATUM);
  display.setTextColor(GOLD, TFT_BLACK);
  display.drawString("VOLUME", 12, VOL_LABEL_Y, 2);
  display.setTextDatum(TR_DATUM);
  display.setTextColor(LIGHT, TFT_BLACK);
  display.drawString(level == 0 ? String("muted") : String(level * 100 / maxLevel) + "%", W - 12, VOL_LABEL_Y, 2);

  drawButton(volumeMinusBtn());
  drawButton(volumePlusBtn());

  int16_t filled = (int32_t)VOL_TRACK_W * level / maxLevel;
  display.fillRoundRect(VOL_TRACK_X, VOL_TRACK_Y, VOL_TRACK_W, VOL_TRACK_H, 4, TFT_BLACK);
  display.drawRoundRect(VOL_TRACK_X, VOL_TRACK_Y, VOL_TRACK_W, VOL_TRACK_H, 4, LIGHT);
  if (filled > 2) display.fillRoundRect(VOL_TRACK_X + 1, VOL_TRACK_Y + 1, filled - 2, VOL_TRACK_H - 2, 3, SAGE);
  int16_t kx = VOL_TRACK_X + filled - KNOB_W / 2;
  display.fillRoundRect(kx, VOL_TRACK_Y + VOL_TRACK_H / 2 - KNOB_H / 2, KNOB_W, KNOB_H, 4, TFT_WHITE);
}

void drawVolumeHint(const String& hint) { drawWrapped(hint, 12, 132, 296, 64, LIGHT); }

void drawBusy(const String& title, const String& detail) {
  display.fillScreen(TFT_BLACK);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(GOLD, TFT_BLACK);
  display.drawString(title, W / 2, H / 2 - 20, 4);
  drawWrapped(detail, 12, H / 2 + 2, 296, 60, LIGHT);
}

void drawBtIndicator(bool connected) {
  display.setTextDatum(MR_DATUM);
  display.setTextColor(connected ? BT_BLUE : TFT_BLACK, TFT_BLACK);
  display.drawString("BT", 204, 14, 2);
}
}  // namespace ui
