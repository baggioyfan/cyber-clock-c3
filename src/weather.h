#ifndef CLOCK_WEATHER_H
#define CLOCK_WEATHER_H
// Current conditions for one point, from open-meteo, over plain HTTP.
#include <Arduino.h>

struct Wx {
  bool     ok      = false;   // have we ever got a good answer
  int      code    = -1;      // WMO weather code
  float    t       = 0;       // current, degC
  float    tmax    = 0;
  float    tmin    = 0;
  uint32_t stamp   = 0;       // millis() of the last successful fetch
};

void     wxInit();
void     wxPoll();            // throttled internally, safe to call in loop()
const Wx& wxData();

#endif // CLOCK_WEATHER_H
