#ifndef CLOCK_CFG_H
#define CLOCK_CFG_H
// ---------------------------------------------------------------------------
// Everything you might want to change, in one place.
// ---------------------------------------------------------------------------
#include <Arduino.h>

// --- place -----------------------------------------------------------------
// Taishun, Wenzhou, Zhejiang. open-meteo snaps to the nearest grid cell
// (27.59N / 119.76E, 506m), which is the valley the town sits in.
#define CITY_LABEL   "TAISHUN"
static const float LAT = 27.557f;
static const float LON = 119.717f;
#define TZ_STR       "CST-8"          // POSIX: China Standard Time, no DST

// --- time ------------------------------------------------------------------
#define NTP_1        "ntp.aliyun.com"
#define NTP_2        "ntp.tencent.com"
#define NTP_3        "cn.pool.ntp.org"

// Re-sync once an hour. The C3's internal RC clock drifts a couple of seconds
// a day once disciplined, so hourly is plenty and costs one UDP round trip.
#define NTP_RESYNC_MS   (60UL * 60UL * 1000UL)

// --- weather ---------------------------------------------------------------
// open-meteo's free tier allows 600 calls/day per IP; every 20 minutes is 72 a
// day. Plain HTTP: no TLS stack, no root certs, ~200KB of flash saved.
#define WX_HOST      "api.open-meteo.com"
#define WX_REFRESH_MS (20UL * 60UL * 1000UL)
#define WX_RETRY_MS   (60UL * 1000UL)     // after a failed fetch

// --- setup AP --------------------------------------------------------------
#define SETUP_SSID   "Clock-Setup"

// --- layout ----------------------------------------------------------------
// The panel is 27.72mm wide, the cube is 25.4mm: everything lives inside a
// 220x220 safe area so nothing glows past the prism's walls.
static const int SAFE = 10;                       // mask border, px

static const int TIME_Y   = 56;
static const int DIG_H    = 64;
static const int DIG_W    = 32;
static const int DIG_T    = 7;                    // stroke thickness
static const int DIG_GAP  = 6;
// 34 .. 208, centred on 121 inside the 220px safe area
static const int DIG_X0   = 34;
static const int DIG_PITCH= DIG_W + DIG_GAP;      // 38
static const int COLON_CX = 121;
static const int DIG_X2   = 138;                  // first minute digit

static const int DATE_Y   = 30;
static const int NET_DOT_X= 222;                  // link indicator, on the
static const int NET_DOT_Y= 30;                   // date line
static const int RULE_Y   = 131;
static const int WX_Y     = 141;                  // weather row top
static const int WX_ICON  = 40;                   // icon box, px
static const int WX_IX    = 68;                   // icon left
static const int TEMP_X   = 118;                  // temperature digits left
static const int TEMP_H   = 30;
static const int TEMP_W   = 18;
static const int TEMP_T   = 5;
static const int TINY_Y   = 200;                  // high/low line

// --- palette ---------------------------------------------------------------
// Warm white on black. Night mode scales everything down rather than dimming
// the backlight, which is tied to 3V3 on this build.
static const uint8_t NIGHT_FROM = 23;              // 23:00 ..
static const uint8_t NIGHT_TO   = 6;               // .. 06:00
static const float   NIGHT_GAIN = 0.55f;

inline uint16_t rgb565(int r, int g, int b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// f: 1.0 day, NIGHT_GAIN at night
inline uint16_t shade(int r, int g, int b, float f) {
  int rr = (int)((float)r * f), gg = (int)((float)g * f), bb = (int)((float)b * f);
  return rgb565(rr > 255 ? 255 : rr, gg > 255 ? 255 : gg, bb > 255 ? 255 : bb);
}

#endif // CLOCK_CFG_H
