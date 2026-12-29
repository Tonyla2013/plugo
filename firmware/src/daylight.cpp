#include "daylight.h"

#include <cmath>
#include <time.h>

namespace {

constexpr float kZenithDeg = 90.833f;

float clampf(float v, float lo, float hi) {
  if (hi < lo) {
    float s = lo;
    lo = hi;
    hi = s;
  }
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

float degToRad(float d) { return d * 3.14159265f / 180.0f; }
float radToDeg(float r) { return r * 180.0f / 3.14159265f; }

float normDeg(float d) {
  while (d < 0.0f) d += 360.0f;
  while (d >= 360.0f) d -= 360.0f;
  return d;
}

float normHours(float h) {
  while (h < 0.0f) h += 24.0f;
  while (h >= 24.0f) h -= 24.0f;
  return h;
}

int dayOfYearLocal() {
  time_t now = time(nullptr);
  if (now < 1700000000) return 180;
  struct tm ti;
  localtime_r(&now, &ti);
  struct tm start = ti;
  start.tm_mon = 0;
  start.tm_mday = 0;
  start.tm_hour = 0;
  start.tm_min = 0;
  start.tm_sec = 0;
  time_t t0 = mktime(&start);
  if (t0 < 0) return 180;
  return (int)((now - t0) / 86400);
}

float sunEventUtcHours(float lat, float lon, bool sunrise) {
  const float lonHour = lon / 15.0f;
  const float approx = (float)dayOfYearLocal() + ((sunrise ? 6.0f : 18.0f) - lonHour) / 24.0f;
  const float meanAnomaly = 0.9856f * approx - 3.289f;
  const float trueLon = normDeg(meanAnomaly + 1.916f * sinf(degToRad(meanAnomaly)) +
                                    0.02f * sinf(degToRad(2.0f * meanAnomaly)) + 282.634f);
  float ra = normDeg(radToDeg(atanf(0.91764f * tanf(degToRad(trueLon)))));
  ra += floorf(trueLon / 90.0f) * 90.0f - floorf(ra / 90.0f) * 90.0f;
  ra /= 15.0f;
  const float sinDec = 0.39782f * sinf(degToRad(trueLon));
  const float cosDec = cosf(asinf(sinDec));
  const float latR = degToRad(fmaxf(-89.5f, fminf(89.5f, lat)));  // pól: cos(lat)=0 → dělení nulou
  const float cosHa =
      (cosf(degToRad(kZenithDeg)) - sinDec * sinf(latR)) / (cosDec * cosf(latR));
  if (cosHa < -1.0f || cosHa > 1.0f) return -1.0f;
  const float ha = sunrise ? 360.0f - radToDeg(acosf(cosHa)) : radToDeg(acosf(cosHa));
  const float lmt = ha / 15.0f + ra - 0.06571f * approx - 6.622f;
  return normHours(lmt - lonHour);
}

int utcOffsetMinutes() {
  time_t now = time(nullptr);
  if (now < 1700000000) return 60;
  struct tm loc;
  struct tm utc;
  localtime_r(&now, &loc);
  gmtime_r(&now, &utc);
  int d = (loc.tm_hour * 60 + loc.tm_min) - (utc.tm_hour * 60 + utc.tm_min);
  if (d > 720) d -= 1440;
  if (d < -720) d += 1440;
  return d;
}

int toLocalMinute(float utcHours) {
  float h = normHours(utcHours + (float)utcOffsetMinutes() / 60.0f);
  int m = (int)lroundf(h * 60.0f);
  m %= 1440;
  if (m < 0) m += 1440;
  return m;
}

}  // namespace

int daylightShiftMinutes(float lat, float lon) {
  lat = clampf(lat, -90.0f, 90.0f);
  lon = clampf(lon, -180.0f, 180.0f);
  const float sr = sunEventUtcHours(lat, lon, true);
  const float ss = sunEventUtcHours(lat, lon, false);
  if (sr < 0.0f || ss < 0.0f) return 0;
  const int sunrise = toLocalMinute(sr);
  const int sunset = toLocalMinute(ss);
  if (sunrise >= sunset) return 0;
  return ((sunrise + sunset) / 2) - 720;
}