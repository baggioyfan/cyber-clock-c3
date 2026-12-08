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

// --- split-flap cards ------------------------------------------------------
// Each digit sits on a plate split at the waist, like a real flap clock: two
// flaps per digit, one hinge at CARD_MID. When a digit changes the old top
// flap falls away and the new bottom flap unfolds. Both are drawn squashed
// towards the hinge, which is what a flap turning about it looks like head-on
// - no 3D maths, just a vertical scale, and at 70px tall the eye buys it.
const int CARD_W   = DIG_W + DIG_GAP;             // 38: the whole pitch, so the
                                                  // black it clears leaves no seam
const int CARD_H   = DIG_H + 6;                   // 70: 3px of air top and bottom
const int CARD_T   = TIME_Y - 3;                  // 53
const int CARD_MID = TIME_Y + DIG_H / 2;          // 88, the hinge
const int HALF_P   = CARD_H / 2;                  // 35, half a plate
const int HALF_D   = DIG_H / 2;                   // 32, half a glyph

inline int   cardX(int i)  { return digitX(i) - 2; }
inline uint16_t cardInk()  { return C(238, 233, 224); }

// Flaps dim as they turn away from the light, which is what sells the motion
// once the plates themselves are gone and everything sits on plain black.
inline uint16_t inkDim(float f) {
  return C((int)(238.0f * f), (int)(233.0f * f), (int)(224.0f * f));
}

// One half of a glyph, squeezed into ty..ty+th. The plate under it has already
// been filled, so this only puts down bars.
void digitHalf(int x, uint8_t mask, uint16_t c, bool upper, int ty, int th) {
  const int t    = DIG_T;
  const int r    = t / 2;
  const int vseg = HALF_D - t / 2;                // 29, a bar cut at the waist
  const float s  = (float)th / (float)HALF_D;
  const float base = upper ? (float)TIME_Y : (float)(TIME_Y + HALF_D);

  // Everything is placed in glyph coordinates, then scaled away from the hinge.
  const int y0 = ty;
  auto Y = [&](int yy) { return y0 + (int)lroundf(((float)yy - base) * s); };
  auto H = [&](int hh) { int v = (int)lroundf((float)hh * s); return v < 1 ? 1 : v; };

  if (upper) {
    if (mask & 0x01) bar(x + r, Y(TIME_Y),           DIG_W - t, H(t),    r, c);  // a
    if (mask & 0x20) bar(x,     Y(TIME_Y + r),       t,         H(vseg), r, c);  // f
    if (mask & 0x02) bar(x + DIG_W - t, Y(TIME_Y + r), t,       H(vseg), r, c);  // b
    if (mask & 0x40) bar(x + r, Y(TIME_Y + vseg),    DIG_W - t, H(r),    r, c);  // g, top lip
  } else {
    if (mask & 0x40) bar(x + r, Y(TIME_Y + HALF_D),  DIG_W - t, H(t - r), r, c); // g, bottom lip
    if (mask & 0x10) bar(x,     Y(TIME_Y + HALF_D),  t,         H(vseg), r, c);  // e
    if (mask & 0x04) bar(x + DIG_W - t, Y(TIME_Y + HALF_D), t,  H(vseg), r, c);  // c
    if (mask & 0x08) bar(x + r, Y(TIME_Y + DIG_H - t), DIG_W - t, H(t),  r, c);  // d
  }
}

void drawPlate(int i, uint8_t mask) {
  const int cx = cardX(i);
  tft->fillRect(cx, CARD_T, CARD_W, CARD_H, TFT_BLACK);
  digit(digitX(i), TIME_Y, DIG_W, DIG_H, DIG_T, mask, cardInk());
}

// One frame of the flip. p runs 0..1 over the whole turn: the top flap falls
// during the first half, the bottom flap unfolds during the second. There is
// no plate: the flaps are drawn straight onto black, so only the glyph moves.
void drawFlipFrame(int i, uint8_t oldMask, uint8_t newMask, float p) {
  const int cx = cardX(i);
  const int dx = digitX(i);

  // The new top is already behind the falling flap; the bottom still shows the
  // old one until the new flap lands on it.
  tft->fillRect(cx, CARD_T, CARD_W, HALF_P, TFT_BLACK);
  digitHalf(dx, newMask, cardInk(), true, TIME_Y, HALF_D);
  tft->fillRect(cx, CARD_MID, CARD_W, HALF_P, TFT_BLACK);
  digitHalf(dx, oldMask, cardInk(), false, CARD_MID, HALF_D);

  if (p < 0.5f) {
    float q = p * 2.0f;
    q = 1.0f - (1.0f - q) * (1.0f - q);         // falls fast, then checks up
    const int hc = (int)lroundf((float)HALF_P * (1.0f - q));
    if (hc > 0) {
      const int ty = CARD_MID - hc;             // hinge stays at the waist
      const int dh = (int)lroundf((float)hc * (float)HALF_D / (float)HALF_P);
      tft->fillRect(cx, ty, CARD_W, hc, TFT_BLACK);
      digitHalf(dx, oldMask, inkDim(1.0f - 0.45f * q), true, ty + (hc - dh), dh);
    }
  } else {
    float q = (p - 0.5f) * 2.0f;
    q = q * q;                                  // starts slow, then drops
    const int hd = (int)lroundf((float)HALF_P * q);
    if (hd > 0) {
      const int dh = (int)lroundf((float)hd * (float)HALF_D / (float)HALF_P);
      tft->fillRect(cx, CARD_MID, CARD_W, hd, TFT_BLACK);
      digitHalf(dx, newMask, inkDim(0.55f + 0.45f * q), false, CARD_MID, dh);
    }
  }
}

// --- flip state ------------------------------------------------------------
struct Slot {
  uint8_t  from, to;
  uint32_t t0;                     // 0 = settled
};
Slot     gSlot[4];
uint8_t  gShown[4]  = {0xFF, 0xFF, 0xFF, 0xFF};
uint32_t gFrameAt   = 0;

const uint32_t FLIP_MS  = 320;     // one full turn
const uint32_t FRAME_MS = 26;      // ~38 fps; the SPI bus is the ceiling

void masksFor(int hh, int mm, uint8_t m[4]) {
  m[0] = SEG[hh / 10];
  m[1] = SEG[hh % 10];
  m[2] = SEG[mm / 10];
  m[3] = SEG[mm % 10];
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
  uint8_t m[4];
  masksFor(hh, mm, m);
  tft->startWrite();
  for (int i = 0; i < 4; i++) {
    gSlot[i].t0 = 0;
    gShown[i]   = m[i];
    drawPlate(i, m[i]);
  }
  colonDots(colonOn, C(150, 154, 162));
  tft->endWrite();
}

void flipTo(int hh, int mm) {
  uint8_t m[4];
  masksFor(hh, mm, m);
  const uint32_t now = millis();
  for (int i = 0; i < 4; i++) {
    if (gShown[i] == m[i]) continue;        // that digit did not change
    gSlot[i].from = gShown[i];
    gSlot[i].to   = m[i];
    gSlot[i].t0   = now ? now : 1;          // 0 means "settled", so never store it
    gShown[i]     = m[i];
  }
  gFrameAt = now;
}

bool flipPoll() {
  const uint32_t now = millis();
  bool busy = false;
  for (int i = 0; i < 4; i++)
    if (gSlot[i].t0) { busy = true; break; }
  if (!busy) return false;
  if ((uint32_t)(now - gFrameAt) < FRAME_MS) return true;

  gFrameAt = now;
  tft->startWrite();
  for (int i = 0; i < 4; i++) {
    if (!gSlot[i].t0) continue;
    const uint32_t dt = now - gSlot[i].t0;
    if (dt >= FLIP_MS) {
      drawPlate(i, gSlot[i].to);
      gSlot[i].t0 = 0;
    } else {
      drawFlipFrame(i, gSlot[i].from, gSlot[i].to, (float)dt / (float)FLIP_MS);
    }
  }
  tft->endWrite();
  return true;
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
