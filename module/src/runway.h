// Runway the aircraft touched down on, and where on it. Ported from the Stripes tracker.
#pragma once

namespace butter {

struct Runway {
  double lat, lon;        // centre
  double headingTrue;     // primary end's landing direction
  double lengthM, widthM;
  char primary[4], secondary[4];          // "26L"
  double primaryThresholdM, secondaryThresholdM;  // displaced threshold length
};

struct RunwayPoint {
  int index;              // which of the runways passed in
  const char* ident;      // points into the Runway
  double lengthFt, widthFt;
  double thresholdFt;     // displaced threshold at the landing end
  double pastThresholdFt; // distance past the (displaced) threshold
  double offsetFt;        // right of centreline positive
};

// Landing direction within this of the aircraft heading counts as that runway.
constexpr double kMaxHeadingDiff = 30;

// The runway whose rectangle contains the point and whose landing direction is
// within maxHeadingDiff of the heading. Flat frame about the runway centre.
bool runwayPoint(const Runway* runways, int n, double lat, double lon, double headingTrue,
                 double maxHeadingDiff, RunwayPoint* out);

// Designator text from facility NUMBER / DESIGNATOR enums.
void runwayIdent(int number, int designator, char out[4]);

}  // namespace butter
