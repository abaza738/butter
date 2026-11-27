#include "runway.h"

#include <math.h>
#include <stdio.h>

#include "detector.h"

namespace butter {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kFtPerNm = 6076.12;
constexpr double kFtPerM = 3.28084;
inline double rad(double d) { return d * kPi / 180.0; }
}  // namespace

bool runwayPoint(const Runway* runways, int n, double lat, double lon, double headingTrue,
                 double maxHeadingDiff, RunwayPoint* out) {
  for (int i = 0; i < n; i++) {
    const Runway& rw = runways[i];
    for (int primary = 1; primary >= 0; primary--) {
      double dir = primary ? rw.headingTrue : fmod(rw.headingTrue + 180, 360);
      if (fabs(angleDiff(headingTrue, dir)) > maxHeadingDiff) continue;
      double north = (lat - rw.lat) * 60 * kFtPerNm;
      double east = (lon - rw.lon) * 60 * kFtPerNm * cos(rad(rw.lat));
      double along = north * cos(rad(dir)) + east * sin(rad(dir));
      double right = -north * sin(rad(dir)) + east * cos(rad(dir));
      double lengthFt = rw.lengthM * kFtPerM, widthFt = rw.widthM * kFtPerM;
      if (fabs(along) > lengthFt / 2 || fabs(right) > widthFt / 2) continue;
      double thresholdFt = (primary ? rw.primaryThresholdM : rw.secondaryThresholdM) * kFtPerM;
      out->index = i;
      out->ident = primary ? rw.primary : rw.secondary;
      out->lengthFt = lengthFt;
      out->widthFt = widthFt;
      out->thresholdFt = thresholdFt;
      out->pastThresholdFt = along + lengthFt / 2 - thresholdFt;
      out->offsetFt = right;
      return true;
    }
  }
  return false;
}

void runwayIdent(int number, int designator, char out[4]) {
  static const char* kCompass[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  static const char* kDesig[] = {"", "L", "R", "C", "W", "A", "B"};
  const char* d = (designator >= 0 && designator < 7) ? kDesig[designator] : "";
  if (number >= 1 && number <= 36) snprintf(out, 4, "%02d%s", number, d);
  else if (number >= 37 && number <= 44) snprintf(out, 4, "%s", kCompass[number - 37]);
  else out[0] = 0;
}

}  // namespace butter
