#ifndef CLOCK_FACE_H
#define CLOCK_FACE_H
// The drawing. Everything is hand-plotted - no fonts made of pixels except for
// the small text lines, so the face stays crisp at any brightness and costs
// almost no flash.
#include <Arduino.h>
#include "lgfx_setup.h"

namespace face {

void init(LGFX* t);

// night scales the palette down instead of the backlight (BLK is on 3V3 here)
void setNight(bool n);

void bootScreen(const char* l1, const char* l2, const char* l3);

void drawRule();                                       // static hairline
// drawTime paints the four plates outright, no animation: use it for the first
// frame and after a full repaint. flipTo() starts a split-flap transition and
// returns at once; flipPoll() pushes it forward, one call per loop().
void drawTime(int hh, int mm, bool colonOn);
void flipTo(int hh, int mm);
bool flipPoll();
void drawColon(bool on);
void drawDate(int yy, int mo, int dd, int wd);        // wd: 0=Sun
void drawWeather(int code, float t, float tmax, float tmin, bool ok);
void drawLink(bool online);

}  // namespace face

#endif // CLOCK_FACE_H
