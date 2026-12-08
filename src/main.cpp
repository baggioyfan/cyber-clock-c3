#include <Arduino.h>

#include "lgfx_setup.h"
#include "cfg.h"
#include "face.h"
#include "net.h"
#include "weather.h"

// ---------------------------------------------------------------------------
// Cyber clock - ESP32-C3 SuperMini + 1.54" 240x240 ST7789 behind a 25.4mm
// beam-splitter cube.
//
// Time comes from SNTP (hourly re-sync), weather from open-meteo (every 20 min,
// plain HTTP). Nothing blocks: the face is only repainted when a field changes,
// so the SPI bus is idle most of the time and WiFi has room to breathe.
//
// Serial console (115200):
//   STATUS      one line of state
//   WIFIRESET   wipe credentials and reboot into the setup AP
// ---------------------------------------------------------------------------

LGFX tft;

namespace {

// SCR_NONE matters: the first loop() has to differ from whatever screen it is
// about to show, otherwise the condition below never fires and the panel sits
// on the black fillScreen() from setup() until the clock is ready.
enum Screen { SCR_NONE, SCR_WAIT, SCR_PAIR, SCR_CLOCK };
Screen gScr = SCR_NONE;

int  gLastHour = -1, gLastMin = -1, gLastDay = -1;
bool gLastColon = true;
bool gNight = false;
bool gLinkInit = false, gLastOnline = false;

// A beam-splitter does ONE mirror reflection, so the picture reaches the eye
// flipped horizontally - never vertically. The panel has to cancel exactly
// that: MADCTL MX (column order reversed), which is rotation 6 in LovyanGFX
// (table index 6 -> MX|MH, no width/height swap, no window offset).
// rotation 4 would be index 4 -> MY|ML, i.e. a vertical flip - wrong axis.
bool gMirror = true;
uint8_t rotValue() { return gMirror ? 6 : 0; }

void waitScreen() {
  // Line 2 is the diagnosis. "ERR 204" is the 4-way handshake timeout, 15/2 is
  // the same story told by another code, 201 means the SSID never showed up on
  // the air. Reading it off the panel beats opening a serial console.
  const bool online = (netState() == NET_ONLINE);
  char line2[16];
  if (online)                         snprintf(line2, sizeof line2, "NTP SYNC");
  else if (netLastReason() != 0)      snprintf(line2, sizeof line2, "ERR %d", netLastReason());
  else                                snprintf(line2, sizeof line2, "CONNECTING");
  face::bootScreen("ESP32-C3", line2,
                   online ? netIp().c_str() : netTargetSsid().c_str());
}

void pairScreen() {
  face::bootScreen("PAIR WITH PHONE", SETUP_SSID, "http://192.168.4.1");
}

void forceClockRedraw() {
  tft.fillScreen(TFT_BLACK);
  face::drawRule();
  gLastHour = gLastMin = gLastDay = -1;
  gLastColon = true;
  gLinkInit  = false;
}

void serviceConsole() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  line.toUpperCase();
  if (line == "STATUS") {
    struct tm t;
    netGetLocalTm(&t);
    const Wx& w = wxData();
    Serial.printf("state=%d ip=%s time=%02d:%02d:%02d wx=%d %.1fC %d\n",
                  (int)netState(), netIp().c_str(), t.tm_hour, t.tm_min, t.tm_sec,
                  (int)w.ok, w.t, w.code);
  } else if (line == "WIFIRESET") {
    netForget();
    delay(300);
    ESP.restart();
  } else if (line == "SCAN") {
    netScan();
  } else if (line == "CRED") {
    netShowCred();
  } else if (line == "MIR") {
    gMirror = !gMirror;
    tft.setRotation(rotValue());
    gScr = SCR_NONE;                 // force the current screen to repaint
    Serial.printf("mirror=%d  setRotation(%d)\n", (int)gMirror, rotValue());
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(rotValue());       // mirrored, to cancel the prism's reflection
  tft.fillScreen(TFT_BLACK);
  face::init(&tft);

  netBegin();
  wxInit();

  Serial.println("cyber-clock: up");
}

void loop() {
  netLoop();
  wxPoll();
  serviceConsole();

  const NetState ns = netState();

  // --- which screen --------------------------------------------------------
  if (ns == NET_AP) {
    if (gScr != SCR_PAIR) { gScr = SCR_PAIR; pairScreen(); }
    return;
  }
  if (!netTimeValid()) {
    static int shownReason = -999;
    const int r = netLastReason();
    if (gScr != SCR_WAIT || r != shownReason) {
      gScr = SCR_WAIT;
      shownReason = r;
      waitScreen();
    }
    return;
  }

  if (gScr != SCR_CLOCK) { gScr = SCR_CLOCK; forceClockRedraw(); }

  struct tm t;
  netGetLocalTm(&t);

  // --- night palette -------------------------------------------------------
  const bool night = (t.tm_hour >= NIGHT_FROM || t.tm_hour < NIGHT_TO);
  if (night != gNight) {
    gNight = night;
    face::setNight(night);
    forceClockRedraw();
  }

  // --- time ----------------------------------------------------------------
  if (t.tm_hour != gLastHour || t.tm_min != gLastMin) {
    // The first frame after a full repaint has nothing to flip away from, so it
    // is painted outright; every later change rolls the plates over.
    if (gLastHour < 0) face::drawTime(t.tm_hour, t.tm_min, true);
    else               face::flipTo(t.tm_hour, t.tm_min);
    gLastHour  = t.tm_hour;
    gLastMin   = t.tm_min;
    gLastColon = true;
  }

  // --- date ----------------------------------------------------------------
  if (t.tm_mday != gLastDay) {
    face::drawDate(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_wday);
    gLastDay = t.tm_mday;
  }

  // --- colon blinks on the second -----------------------------------------
  const bool colon = (t.tm_sec & 1) == 0;
  if (colon != gLastColon) {
    face::drawColon(colon);
    gLastColon = colon;
  }

  // --- weather -------------------------------------------------------------
  const Wx& w = wxData();
  static bool  lastOk = false;
  static float lastT = 1e9f;
  static int   lastCode = -999;
  static float lastMax = 1e9f, lastMin = 1e9f;
  if (w.ok != lastOk || w.t != lastT || w.code != lastCode ||
      w.tmax != lastMax || w.tmin != lastMin) {
    face::drawWeather(w.code, w.t, w.tmax, w.tmin, w.ok);
    lastOk = w.ok; lastT = w.t; lastCode = w.code;
    lastMax = w.tmax; lastMin = w.tmin;
  }

  // --- link dot on the date line ------------------------------------------
  const bool online = (ns == NET_ONLINE);
  if (!gLinkInit || online != gLastOnline) {
    face::drawLink(online);
    gLastOnline = online;
    gLinkInit = true;
  }

  // --- split-flap animation ------------------------------------------------
  // Runs a frame every ~26ms while a plate is turning. Cheap when idle: it
  // returns after one comparison per digit.
  face::flipPoll();
}
