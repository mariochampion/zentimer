#include "ui.h"
#include "config.h"  // MINUTE_MS, for the per-minute break blocks

// GFX free fonts used here (FreeSans9pt7b, FreeMono12pt7b, FreeMonoBold24pt7b) come in through
// TFT_eSPI.h when LOAD_GFXFF is set; only the ones referenced end up in flash.
#include <vector>

namespace {
TFT_eSPI display;

constexpr int16_t W = 320;
constexpr int16_t H = 240;

// Break screen's per-minute bar area
constexpr int16_t BAR_X = 10, BAR_Y = 173, BAR_W = 299, BAR_H = 10;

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

// --- Focus blocks (canvas "Focus blocks" row). Positions are absolute, from the build notes. ---
namespace {
// A block covers one tile, or several merged tiles (the big centre of the 15 min layout).
struct Cell { uint8_t col, row, colSpan, rowSpan; };  // 0-based
struct BlockLayout {
  int16_t w, h, gap;            // tile size (golden ratio, ~1.618:1) and gap between tiles
  const int16_t* xs;            // column x positions
  const int16_t* ys;            // row y positions
  const Cell* order;            // fill order: clockwise, ending on the centre
  uint8_t n;
  uint8_t labelFont;            // TFT font for the centre number
};
// 15 min: 5x4 tiles; the 14 around the edge are blocks 1-14, the inner 3x2 is one centre block
const int16_t P15_X[] = {37, 87, 137, 187, 237}, P15_Y[] = {49, 82, 115, 148};
const Cell P15_ORDER[] = {{0, 0, 1, 1}, {1, 0, 1, 1}, {2, 0, 1, 1}, {3, 0, 1, 1}, {4, 0, 1, 1},
                          {4, 1, 1, 1}, {4, 2, 1, 1}, {4, 3, 1, 1}, {3, 3, 1, 1}, {2, 3, 1, 1},
                          {1, 3, 1, 1}, {0, 3, 1, 1}, {0, 2, 1, 1}, {0, 1, 1, 1}, {1, 1, 3, 2}};
const int16_t G5_X[] = {37, 87, 137, 187, 237}, G5_Y[] = {33, 66, 99, 132, 165};
const Cell G5_ORDER[] = {{0, 0, 1, 1}, {1, 0, 1, 1}, {2, 0, 1, 1}, {3, 0, 1, 1}, {4, 0, 1, 1},
                         {4, 1, 1, 1}, {4, 2, 1, 1}, {4, 3, 1, 1}, {4, 4, 1, 1}, {3, 4, 1, 1},
                         {2, 4, 1, 1}, {1, 4, 1, 1}, {0, 4, 1, 1}, {0, 3, 1, 1}, {0, 2, 1, 1},
                         {0, 1, 1, 1}, {1, 1, 1, 1}, {2, 1, 1, 1}, {3, 1, 1, 1}, {3, 2, 1, 1},
                         {3, 3, 1, 1}, {2, 3, 1, 1}, {1, 3, 1, 1}, {1, 2, 1, 1}, {2, 2, 1, 1}};
const int16_t G3_X[] = {33, 119, 205}, G3_Y[] = {33, 88, 143};
const Cell G3_ORDER[] = {{0, 0, 1, 1}, {1, 0, 1, 1}, {2, 0, 1, 1}, {2, 1, 1, 1}, {2, 2, 1, 1},
                         {1, 2, 1, 1}, {0, 2, 1, 1}, {0, 1, 1, 1}, {1, 1, 1, 1}};

const BlockLayout LAYOUTS[] = {
    {45, 28, 5, P15_X, P15_Y, P15_ORDER, 15, 4},  // Perimeter15 (centre block 145x61 at 87,82)
    {45, 28, 5, G5_X, G5_Y, G5_ORDER, 25, 2},     // Grid5
    {81, 50, 5, G3_X, G3_Y, G3_ORDER, 9, 4},      // Grid3
};
constexpr uint16_t CENTRE_GREY = 0x8410;  // #808080

const BlockLayout* focusLayout = &LAYOUTS[0];
String centreLabel = "15";
int shownBlocks = 0;  // how many blocks are drawn filled right now

void drawFocusBlock(uint8_t i, bool filled) {
  const BlockLayout& L = *focusLayout;
  const Cell& c = L.order[i];
  int16_t x = L.xs[c.col], y = L.ys[c.row];
  int16_t w = c.colSpan * L.w + (c.colSpan - 1) * L.gap;
  int16_t h = c.rowSpan * L.h + (c.rowSpan - 1) * L.gap;
  display.fillRoundRect(x, y, w, h, 3, filled ? ui::GOLD : TFT_BLACK);
  if (!filled) display.drawRoundRect(x, y, w, h, 3, ui::LIGHT);
  if (i == L.n - 1) {  // the centre block, last to fill, shows the session length
    display.setTextDatum(MC_DATUM);
    display.setTextColor(filled ? TFT_WHITE : CENTRE_GREY, filled ? ui::GOLD : TFT_BLACK);
    display.drawString(centreLabel, x + w / 2, y + h / 2, L.labelFont);
  }
}
}  // namespace

void setFocusLayout(FocusLayout layout, const String& label) {
  focusLayout = &LAYOUTS[(int)layout];
  centreLabel = label;
}

void drawSession(Mode mode, const Button& backBtn, const Button& pauseBtn) {
  display.fillScreen(TFT_BLACK);
  if (mode == Mode::Focus) {
    display.setTextDatum(TL_DATUM);
    display.setTextColor(GOLD, TFT_BLACK);
    display.drawString("FOCUS", 10, 8, 2);
    for (uint8_t i = 0; i < focusLayout->n; i++) drawFocusBlock(i, false);
    shownBlocks = 0;
  }
  // Break: per-minute bar blocks, drawn by drawCountdown().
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
  if (mode != Mode::Focus) return drawMinuteBlocks(remainingMs, totalMs, paused);

  // Block k (0-based) fills once (k+1)/n of the session has fully elapsed. Pausing just freezes
  // this. Only blocks that change are redrawn (a full redraw flickers).
  uint8_t n = focusLayout->n;
  uint64_t elapsed = totalMs - remainingMs;
  int done = totalMs ? (int)(elapsed * n / totalMs) : 0;
  if (done > n) done = n;
  if (done == shownBlocks) return;
  if (done < shownBlocks) {  // shouldn't happen mid-session; redraw all to be safe
    for (uint8_t i = 0; i < n; i++) drawFocusBlock(i, i < done);
  } else {
    for (int i = shownBlocks; i < done; i++) drawFocusBlock(i, true);
  }
  shownBlocks = done;
  Serial.printf("[blocks] %d of %u filled\n", done, (unsigned)n);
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

// --- Volume control: area y 144..198 on the Speaker screen, just above Back/Test/Change (y 200) ---
namespace {
constexpr int16_t VOL_AREA_Y = 144, VOL_AREA_H = 54;
constexpr int16_t VOL_LABEL_Y = 146;
constexpr int16_t VOL_BTN_Y = 164, VOL_BTN_H = 32, VOL_BTN_W = 44;
constexpr int16_t VOL_TRACK_X = 66, VOL_TRACK_W = 188, VOL_TRACK_Y = 174, VOL_TRACK_H = 12;
constexpr int16_t VOL_HIT_X0 = 56, VOL_HIT_X1 = 264, VOL_HIT_Y0 = 160, VOL_HIT_Y1 = 199;  // generous for fingers
constexpr int16_t KNOB_W = 10, KNOB_H = 28;
constexpr int16_t SPEAKER_HINT_Y = 60, SPEAKER_HINT_H = 82;  // between the status line and the volume area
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
  display.fillRect(0, VOL_AREA_Y, W, VOL_AREA_H, TFT_BLACK);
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

void drawSpeakerHint(const String& hint) { drawWrapped(hint, 12, SPEAKER_HINT_Y, 296, SPEAKER_HINT_H, LIGHT); }

// --- Chimes picker: card area x 62..258, y 60..196, arrows either side ---
namespace {
constexpr int16_t CARD_X = 62, CARD_Y = 60, CARD_W = 196, CARD_H = 136;
}

Button chimePrevBtn() { return button(8, 88, 48, 80, "<", SAGE, TEXT_DARK, 4); }
Button chimeNextBtn() { return button(264, 88, 48, 80, ">", SAGE, TEXT_DARK, 4); }

bool chimeCardHit(int16_t x, int16_t y) {
  return x >= CARD_X && x < CARD_X + CARD_W && y >= CARD_Y && y < CARD_Y + CARD_H;
}

void drawChimeCard(const String& name, const String& length, size_t index, size_t count, bool current) {
  display.fillRect(CARD_X, CARD_Y, CARD_W, CARD_H, TFT_BLACK);
  // Name: big if it fits on one line, otherwise wrapped smaller
  if (display.textWidth(name, 4) <= CARD_W) {
    display.setTextDatum(MC_DATUM);
    display.setTextColor(TFT_WHITE, TFT_BLACK);
    display.drawString(name, CARD_X + CARD_W / 2, CARD_Y + 34, 4);
  } else {
    drawWrapped(name, CARD_X, CARD_Y + 8, CARD_W, 52, TFT_WHITE);
  }
  display.setTextDatum(MC_DATUM);
  display.setTextColor(LIGHT, TFT_BLACK);
  display.drawString(length, CARD_X + CARD_W / 2, CARD_Y + 74, 2);
  display.setTextColor(0x8410, TFT_BLACK);  // #808080
  display.drawString(String(index + 1) + " of " + String(count), CARD_X + CARD_W / 2, CARD_Y + 96, 2);
  if (current) {
    display.setTextColor(GREEN, TFT_BLACK);
    display.drawString("current chime", CARD_X + CARD_W / 2, CARD_Y + 120, 2);
  }
}

void drawChimeMessage(const String& message) { drawWrapped(message, 12, 70, 296, 110, LIGHT); }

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
