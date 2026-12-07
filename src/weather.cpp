#include "weather.h"
#include "cfg.h"

#include <WiFi.h>
#include <HTTPClient.h>

// ---------------------------------------------------------------------------
// open-meteo answers plain HTTP, which is the whole reason this build has no
// TLS stack: no mbedtls, no root bundle, ~200KB of flash and ~40KB of heap
// saved on a part that has neither to spare.
//
// The JSON is small and fixed, so a parser would be more code than the job
// needs. Two anchors - "current" and "daily" - and then the first number after
// each key. `current_units` also carries a "temperature_2m" key, whose value is
// the string "°C", so every lookup is confined to its object.
// ---------------------------------------------------------------------------

namespace {

Wx  gWx;
uint32_t gNext = 0;          // millis() of the next attempt
bool     gFirst = true;

// first number after "key": in s, tolerating an opening '[' (daily arrays)
bool numAfter(const char* s, const char* key, float* out) {
  char pat[40];
  snprintf(pat, sizeof(pat), "\"%s\":", key);
  const char* p = strstr(s, pat);
  if (!p) return false;
  p += strlen(pat);
  while (*p == ' ') p++;
  if (*p == '"') return false;                 // a units string, not a value
  while (*p && *p != '-' && *p != '+' && *p != '.' && (*p < '0' || *p > '9')) p++;
  if (!*p) return false;
  *out = (float)atof(p);
  return true;
}

bool fetch() {
  char url[220];
  snprintf(url, sizeof(url),
           "http://" WX_HOST "/v1/forecast?latitude=%.3f&longitude=%.3f"
           "&current=temperature_2m,weather_code"
           "&daily=temperature_2m_max,temperature_2m_min"
           "&timezone=Asia%%2FShanghai&forecast_days=1",
           LAT, LON);

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(6000);
  http.setTimeout(8000);
  http.setReuse(false);
  if (!http.begin(client, url)) return false;

  const int code = http.GET();
  if (code != 200) {
    Serial.printf("wx: http %d\n", code);
    http.end();
    return false;
  }

  String body = http.getString();
  http.end();
  if (body.length() < 40) return false;

  const char* s = body.c_str();
  const char* cur = strstr(s, "\"current\":{");
  const char* day = strstr(s, "\"daily\":{");
  if (!cur) return false;

  float t, wc, tmax, tmin;
  if (!numAfter(cur, "temperature_2m", &t)) return false;
  if (!numAfter(cur, "weather_code", &wc))   return false;

  gWx.t    = t;
  gWx.code = (int)wc;
  if (day) {
    if (numAfter(day, "temperature_2m_max", &tmax)) gWx.tmax = tmax;
    if (numAfter(day, "temperature_2m_min", &tmin)) gWx.tmin = tmin;
  }
  gWx.ok    = true;
  gWx.stamp = millis();
  return true;
}

}  // namespace

void wxInit() {
  gNext  = 0;                // fetch as soon as WiFi is up
  gFirst = true;
}

void wxPoll() {
  if (WiFi.status() != WL_CONNECTED) return;
  const uint32_t now = millis();
  if (!gFirst && (int32_t)(now - gNext) < 0) return;
  gFirst = false;

  if (fetch()) {
    Serial.printf("wx: %.1fC code %d  %.0f/%.0f\n", gWx.t, gWx.code, gWx.tmax, gWx.tmin);
    gNext = now + WX_REFRESH_MS;
  } else {
    gNext = now + WX_RETRY_MS;
  }
}

const Wx& wxData() { return gWx; }
