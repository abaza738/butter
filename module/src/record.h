// One landing as a single JSON line (landings.jsonl). Format version 1:
// fields may be added, never renamed.
#pragma once

#include "detector.h"
#include "runway.h"

namespace butter {

struct Meta {
  const char* timeUtc;    // "2026-11-27T18:42:05Z"
  const char* title;      // aircraft TITLE (livery name)
  const char* atcModel;
  const char* airport;    // ICAO or "" when unknown
  const Runway* runways;  // that airport's runways, may be null
  int runwayCount;
};

// Writes one line without the trailing newline. Returns length, or -1 if cap is too small.
int landingJson(char* buf, int cap, const Landing& l, const Meta& m);

// Short summary for the strip: {"g":1.18,"rate_fpm":142,"bounces":0}
int stripJson(char* buf, int cap, const Landing& l);

}  // namespace butter
