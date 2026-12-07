#include "face.h"
#include "cfg.h"

#include <math.h>
#include <stdio.h>

// ---------------------------------------------------------------------------
// The face is plotted, not typeset. Digits are seven bars, the weather icon is
// built out of circles and bars, and only the two small text lines use a font.
// On a 240px panel behind a 25mm cube that reads much sharper than a scaled
// bitmap font, and it costs nothing in flash.
// ---------------------------------------------------------------------------

namespace face {
namespace {

LGFX*  tft   = nullptr;
float  gain  = 1.0f;          // 1.0 by day, NIGHT_GAIN at night

inline uint16_t C(int r, int g, int b) { return shade(r, g, b, gain); }

// --- seven-segment ---------------------------------------------------------
// bit0..bit6 = a b c d e f g, the usual order
const uint8_t SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

inline void bar(int x, int y, int w, int h, int r, uint16_t c) {
  if (w <= 0 || h <= 0) return;
  const int lim = (w < h ? w : h) / 2;
  if (r > lim) r = lim;
  if (r < 0) r = 0;
  tft->fillRoundRect(x, y, w, h, r, c);
}

void digit(int x, int y, int w, int h, int t, uint8_t mask, uint16_t c) {
  const int r    = t / 2;
  const int half = h / 2;
  const int vlen = half - t / 2 + 1;          // vertical bar length
  if (mask & 0x01) bar(x + t / 2, y,             w - t, t, r, c);   // a
  if (mask & 0x02) bar(x + w - t, y + t / 2,     t, vlen,  r, c);   // b
  if (mask & 0x04) bar(x + w - t, y + half - 1,  t, vlen,  r, c);   // c
  if (mask & 0x08) bar(x + t / 2, y + h - t,     w - t, t, r, c);   // d
  if (mask & 0x10) bar(x,         y + half - 1,  t, vlen,  r, c);   // e
  if (mask & 0x20) bar(x,         y + t / 2,     t, vlen,  r, c);   // f
  if (mask & 0x40) bar(x + t / 2, y + half - t / 2, w - t, t, r, c); // g
}

// --- time layout -----------------------------------------------------------
// Four digits, a colon slot between the pairs: 34..208, centred on 121.
const int TX     = DIG_X0;
const int PITCH  = DIG_PITCH;
const int D2     = DIG_X2;
const int TIME_H = DIG_H;

inline int digitX(int i) {
  switch (i) {
    case 0: return TX;
    case 1: return TX + PITCH;
    case 2: return D2;
    default: return D2 + PITCH;
  }
}

const int COLON_R  = 4;                           // dot radius
const int COLON_Y1 = TIME_Y + TIME_H * 3 / 10;
const int COLON_Y2 = TIME_Y + TIME_H * 6 / 10;

void colonDots(bool on, uint16_t cOn) {
  const uint16_t c = on ? cOn : C(0, 0, 0);
  tft->fillCircle(COLON_CX, COLON_Y1, COLON_R, c);
  tft->fillCircle(COLON_CX, COLON_Y2, COLON_R, c);
}

// --- weather icons ---------------------------------------------------------
void sun(int cx, int cy, uint16_t body, uint16_t ray) {
  tft->fillCircle(cx, cy, 8, body);
  for (int i = 0; i < 8; i++) {
    // eight marks on a circle of radius 14; the diagonals sit at 45 degrees
    static const int8_t DX[8] = {0, 10, 14, 10, 0, -10, -14, -10};
    static const int8_t DY[8] = {-14, -10, 0, 10, 14, 10, 0, -10};
    tft->fillCircle(cx + DX[i], cy + DY[i], 2, ray);
  }
}

void moon(int cx, int cy, uint16_t body) {
  tft->fillCircle(cx, cy, 9, body);
  tft->fillCircle(cx + 6, cy - 4, 8, C(0, 0, 0));   // bite it, the sky is black
}

void cloud(int cx, int cy, uint16_t c) {
  tft->fillCircle(cx - 8, cy + 3, 8, c);
  tft->fillCircle(cx + 2, cy - 1, 10, c);
  tft->fillCircle(cx + 11, cy + 4, 6, c);
  tft->fillRect(cx - 16, cy + 3, 27, 7, c);
  tft->fillRoundRect(cx - 16, cy + 7, 28, 4, 2, c);
}

enum { I_SUN, I_MOON, I_PART, I_CLOUD, I_FOG, I_DRIZ, I_RAIN, I_SNOW,
       I_SHOWR, I_THUNDER, I_NA };

int iconFor(int code, bool night) {
  if (code == 0)                    return night ? I_MOON : I_SUN;
  if (code == 1)                    return night ? I_MOON : I_PART;
  if (code == 2)                    return I_PART;
  if (code == 3)                    return I_CLOUD;
  if (code == 45 || code == 48)     return I_FOG;
  if (code >= 51 && code <= 57)     return I_DRIZ;
  if (code >= 61 && code <= 67)     return I_RAIN;
  if (code >= 71 && code <= 77)     return I_SNOW;
  if (code >= 80 && code <= 82)     return I_SHOWR;
  if (code == 85 || code == 86)     return I_SNOW;
  if (code >= 95)                   return I_THUNDER;
  return I_NA;
}

void drawIcon(int kind) {
  const int cx = WX_IX + WX_ICON / 2;
  const int cy = WX_Y + WX_ICON / 2;
  const uint16_t sunC  = C(255, 198, 72);
  const uint16_t rayC  = C(176, 132, 44);
  const uint16_t clC   = C(176, 186, 196);
  const uint16_t clDk  = C(126, 136, 148);
  const uint16_t rainC = C(112, 176, 255);
  const uint16_t snowC = C(226, 240, 255);

  switch (kind) {
    case I_SUN:
      sun(cx, cy, sunC, rayC);
      break;
    case I_MOON:
      moon(cx, cy, C(230, 226, 200));
      break;
    case I_PART:
      sun(cx + 6, cy - 7, sunC, rayC);
      cloud(cx - 4, cy + 6, clC);
      break;
    case I_CLOUD:
      cloud(cx, cy, clC);
      break;
    case I_FOG:
      bar(cx - 16, cy - 7, 32, 4, 2, clDk);
      bar(cx - 11, cy,     28, 4, 2, clC);
      bar(cx - 18, cy + 7, 30, 4, 2, clDk);
      break;
    case I_DRIZ:
      cloud(cx, cy - 5, clC);
      bar(cx - 9,  cy + 10, 2, 5, 1, rainC);
      bar(cx - 1,  cy + 12, 2, 5, 1, rainC);
      bar(cx + 7,  cy + 10, 2, 5, 1, rainC);
      break;
    case I_RAIN:
      cloud(cx, cy - 6, clC);
      bar(cx - 10, cy + 9,  2, 9, 1, rainC);
      bar(cx - 2,  cy + 11, 2, 9, 1, rainC);
      bar(cx + 6,  cy + 9,  2, 9, 1, rainC);
      break;
    case I_SHOWR:
      cloud(cx, cy - 6, clC);
      bar(cx - 12, cy + 8,  2, 7, 1, rainC);
      bar(cx - 3,  cy + 11, 2, 7, 1, rainC);
      bar(cx + 6,  cy + 8,  2, 7, 1, rainC);
      bar(cx + 13, cy + 12, 2, 6, 1, rainC);
      break;
    case I_SNOW:
      cloud(cx, cy - 6, clC);
      for (int i = -1; i <= 1; i++) {
        const int sx = cx + i * 9, sy = cy + 11;
        bar(sx - 3, sy - 1, 7, 2, 1, snowC);
        bar(sx - 1, sy - 3, 2, 7, 1, snowC);
      }
      break;
    case I_THUNDER: {
      cloud(cx, cy - 6, clC);
      const uint16_t bolt = C(255, 216, 64);
      // a stepped bolt: two slabs offset, which reads as a zigzag at this size
      tft->fillTriangle(cx + 1, cy + 5, cx + 8, cy + 5, cx - 2, cy + 17, bolt);
      tft->fillTriangle(cx - 2, cy + 17, cx + 8, cy + 5, cx + 3, cy + 17, bolt);
      break;
    }
    default: {
      // no data: a dashed outline so it is obvious the fetch never landed
      for (int i = 0; i < 4; i++) bar(cx - 16 + i * 9, cy - 2, 6, 3, 1, clDk);
      break;
    }
  }
}

// --- temperature -----------------------------------------------------------
void tempDigits(float v, int x, int y) {
  const uint16_t c = C(236, 232, 222);
  int iv = (int)(v + (v < 0 ? -0.5f : 0.5f));
  if (iv > 99)  iv = 99;
  if (iv < -9)  iv = -9;
  int px = x;
  if (iv < 0) {
    bar(px, y + TEMP_H / 2 - 2, 7, TEMP_T, 2, c);      // minus sign
    px += 10;
    iv = -iv;
  }
  if (iv >= 10) { digit(px, y, TEMP_W, TEMP_H, TEMP_T, SEG[iv / 10], c); px += TEMP_W + TEMP_T; }
  digit(px, y, TEMP_W, TEMP_H, TEMP_T, SEG[iv % 10], c);
  px += TEMP_W + 4;
  // degree mark: a ring, drawn as a filled dot with a black centre
  tft->fillCircle(px + 4, y + 4, 4, c);
  tft->fillCircle(px + 4, y + 4, 2, C(0, 0, 0));
}

const char* const WD[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

inline void textMid(int x, int y, const char* s, const lgfx::IFont* f, uint16_t c) {
  tft->setFont(f);
  tft->setTextDatum(textdatum_t::middle_center);
  tft->setTextColor(c);
  tft->drawString(s, x, y);
}

}  // namespace

void init(LGFX* t) {
  tft = t;
  tft->fillScreen(TFT_BLACK);
}

void setNight(bool n) { gain = n ? NIGHT_GAIN : 1.0f; }

// ---------------------------------------------------------------------------
void drawRule() {
  tft->startWrite();
  tft->fillRect(60, RULE_Y, 120, 1, C(46, 50, 56));
  tft->endWrite();
}

// ---------------------------------------------------------------------------
void drawTime(int hh, int mm, bool colonOn) {
  const uint16_t c = C(238, 233, 224);
  const int d[4] = {hh / 10, hh % 10, mm / 10, mm % 10};
  tft->startWrite();
  tft->fillRect(TX - 4, TIME_Y - 3, (D2 + PITCH + DIG_W) - TX + 8, TIME_H + 6, TFT_BLACK);
  for (int i = 0; i < 4; i++)
    digit(digitX(i), TIME_Y, DIG_W, DIG_H, DIG_T, SEG[d[i]], c);
  colonDots(colonOn, C(150, 154, 162));
  tft->endWrite();
}

void drawColon(bool on) {
  tft->startWrite();
  // repaint just the two dots; the digits stay untouched
  tft->fillRect(COLON_CX - COLON_R - 1, COLON_Y1 - COLON_R - 1,
                COLON_R * 2 + 2, COLON_R * 2 + 2, TFT_BLACK);
  tft->fillRect(COLON_CX - COLON_R - 1, COLON_Y2 - COLON_R - 1,
                COLON_R * 2 + 2, COLON_R * 2 + 2, TFT_BLACK);
  colonDots(on, C(150, 154, 162));
  tft->endWrite();
}

// ---------------------------------------------------------------------------
void drawDate(int yy, int mo, int dd, int wd) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%s  %02d-%02d", WD[wd % 7], mo, dd);
  tft->startWrite();
  tft->fillRect(SAFE, DATE_Y - 9, 240 - 2 * SAFE, 18, TFT_BLACK);
  textMid(120, DATE_Y, buf, &fonts::Font2, C(152, 158, 168));
  tft->endWrite();
  (void)yy;
}

// ---------------------------------------------------------------------------
void drawWeather(int code, float t, float tmax, float tmin, bool ok) {
  // clear the whole weather block: icon, temperature, high/low
  tft->startWrite();
  tft->fillRect(SAFE, WX_Y - 4, 240 - 2 * SAFE, (TINY_Y + 18) - (WX_Y - 4), TFT_BLACK);

  drawIcon(ok ? iconFor(code, false) : I_NA);
  if (ok) tempDigits(t, TEMP_X, WX_Y + 6);

  if (ok) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%d / %d", (int)lroundf(tmax), (int)lroundf(tmin));
    textMid(120, TINY_Y + 6, buf, &fonts::Font2, C(124, 130, 140));
  }
  tft->endWrite();
}

// ---------------------------------------------------------------------------
// Link state is one dot on the date line - a whole status row at the bottom
// cost more vertical room than the information is worth.
void drawLink(bool online) {
  tft->startWrite();
  tft->fillRect(NET_DOT_X - 5, NET_DOT_Y - 5, 11, 11, TFT_BLACK);
  tft->fillCircle(NET_DOT_X, NET_DOT_Y, 3, online ? C(96, 196, 128) : C(112, 58, 62));
  tft->endWrite();
}

// ---------------------------------------------------------------------------
void bootScreen(const char* l1, const char* l2, const char* l3) {
  tft->startWrite();
  tft->fillScreen(TFT_BLACK);
  textMid(120, 92,  l1, &fonts::Font2, C(150, 156, 166));
  textMid(120, 118, l2, &fonts::Font4, C(238, 233, 224));
  textMid(120, 150, l3, &fonts::Font2, C(120, 126, 136));
  tft->endWrite();
}

}  // namespace face
