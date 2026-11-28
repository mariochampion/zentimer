#include "keyboard.h"
#include "ui.h"

namespace {
enum Layer { LOWER = 0, UPPER = 1, SYMBOLS = 2 };

// ' ' = no key in that slot
const char* const ROWS[3][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl/", "zxcvbnm.-_"},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL/", "ZXCVBNM.-_"},
    {"!@#$%^&*()", "`~+=[]{}\\|", ":;\"'<>,?/ ", "1234567890"},
};

// Design: all keys sage with white text, 32px tall, 3px between rows
constexpr int16_t KEY_Y0 = 50, KEY_STEP_Y = 35, KEY_H = 32;
constexpr int16_t KEY_STEP_X = 32, KEY_W = 30;
constexpr int16_t BOT_Y = 206, BOT_H = 32;
constexpr int16_t BOT_X[5] = {0, 58, 116, 206, 264};
constexpr int16_t BOT_W[5] = {56, 56, 88, 56, 56};
enum Bottom { B_CAPS, B_SYMS, B_SPACE, B_DEL, B_OK };

String title_, text_;
bool masked_ = false;
size_t maxLen_ = 64;
Layer layer = LOWER;

Button cancelBtn() { return ui::button(256, 6, 62, 32, "Cancel", ui::SAGE, TFT_WHITE, 2); }

Button keyBtn(int r, int c) {
  return ui::button(int16_t(1 + c * KEY_STEP_X), int16_t(KEY_Y0 + r * KEY_STEP_Y), KEY_W, KEY_H,
                    String(ROWS[layer][r][c]), ui::SAGE, TFT_WHITE, 2);
}

Button bottomBtn(int i) {
  const char* label = "";
  uint16_t color = ui::SAGE;
  switch (i) {
    case B_CAPS: label = layer == UPPER ? "ABC" : "abc"; break;
    case B_SYMS: label = layer == SYMBOLS ? "abc" : "#+="; break;
    case B_SPACE: label = "space"; break;
    case B_DEL: label = "del"; break;
    case B_OK: label = "OK"; break;
  }
  return ui::button(BOT_X[i], BOT_Y, BOT_W[i], BOT_H, label, color, TFT_WHITE, 2);
}

void flash(Button b) {  // brief highlight so taps feel registered (keys are already white text)
  uint16_t normal = b.color;
  b.color = ui::NEUTRAL;
  ui::drawButton(b);
  delay(60);
  b.color = normal;
  ui::drawButton(b);
}

void drawField() {
  TFT_eSPI& d = ui::tft();
  d.fillRect(0, 0, 254, 48, TFT_BLACK);
  d.setTextDatum(TL_DATUM);
  d.setTextColor(ui::LIGHT, TFT_BLACK);
  d.drawString(title_, 4, 2, 2);
  d.drawRect(2, 20, 250, 26, ui::NEUTRAL);

  String shown = text_;
  if (masked_ && shown.length() > 1) {
    String stars;
    for (size_t i = 0; i + 1 < shown.length(); i++) stars += '*';
    shown = stars + shown[shown.length() - 1];
  }
  shown += "_";  // cursor
  while (shown.length() > 1 && d.textWidth(shown, 2) > 242) shown.remove(0, 1);  // show the end
  d.setTextColor(TFT_WHITE, TFT_BLACK);
  d.drawString(shown, 6, 25, 2);
}

void drawKeys() {
  ui::tft().fillRect(0, KEY_Y0 - 2, 320, 240 - (KEY_Y0 - 2), TFT_BLACK);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 10; c++)
      if (ROWS[layer][r][c] != ' ') ui::drawButton(keyBtn(r, c));
  for (int i = 0; i < 5; i++) ui::drawButton(bottomBtn(i));
}
}  // namespace

namespace kb {

void open(const String& title, const String& initial, bool masked, size_t maxLen) {
  title_ = title;
  text_ = initial;
  masked_ = masked;
  maxLen_ = maxLen;
  layer = LOWER;
  ui::tft().fillScreen(TFT_BLACK);
  drawField();
  ui::drawButton(cancelBtn());
  drawKeys();
}

Result tap(int16_t x, int16_t y) {
  if (ui::hit(cancelBtn(), x, y)) return Result::Cancel;

  if (y >= KEY_Y0 && y < KEY_Y0 + 4 * KEY_STEP_Y) {
    int r = (y - KEY_Y0) / KEY_STEP_Y;
    int c = x / KEY_STEP_X;
    if (c > 9) c = 9;
    char ch = ROWS[layer][r][c];
    if (ch == ' ' || text_.length() >= maxLen_) return Result::None;
    text_ += ch;
    flash(keyBtn(r, c));
    drawField();
    return Result::None;
  }

  for (int i = 0; i < 5; i++) {
    if (!ui::hit(bottomBtn(i), x, y)) continue;
    switch (i) {
      case B_CAPS:
        layer = layer == UPPER ? LOWER : UPPER;
        drawKeys();
        break;
      case B_SYMS:
        layer = layer == SYMBOLS ? LOWER : SYMBOLS;
        drawKeys();
        break;
      case B_SPACE:
        if (text_.length() < maxLen_) text_ += ' ';
        flash(bottomBtn(i));
        drawField();
        break;
      case B_DEL:
        if (text_.length()) text_.remove(text_.length() - 1);
        flash(bottomBtn(i));
        drawField();
        break;
      case B_OK:
        return Result::Ok;
    }
    return Result::None;
  }
  return Result::None;
}

const String& text() { return text_; }

}  // namespace kb
