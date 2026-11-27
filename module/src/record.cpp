#include "record.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

namespace butter {

namespace {


struct Out {
  char* p;
  int cap, len;
  bool ok = true;
  void put(const char* fmt, ...) {
    if (!ok) return;
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(p + len, cap - len, fmt, a);
    va_end(a);
    if (n < 0 || n >= cap - len) ok = false;
    else len += n;
  }
  void str(const char* s) {  // JSON string with escaping
    put("\"");
    for (; s && *s && ok; s++) {
      unsigned char c = (unsigned char)*s;
      if (c == '"' || c == '\\') put("\\%c", c);
      else if (c < 0x20) put("\\u%04x", c);
      else put("%c", c);
    }
    put("\"");
  }
};

// Rounded, with -0 folded into 0 so the file never reads "-0".
double r0(double v) { return round(v) + 0.0; }
double r1(double v) { return round(v * 10) / 10 + 0.0; }
double r2(double v) { return round(v * 100) / 100 + 0.0; }

}  // namespace

int landingJson(char* buf, int cap, const Landing& l, const Meta& m) {
  Out o{buf, cap, 0};
  RunwayPoint first{};
  bool haveRunway = l.count > 0 &&
      runwayPoint(m.runways, m.runwayCount, l.contacts[0].lat, l.contacts[0].lon, l.contacts[0].headingTrue,
                  kMaxHeadingDiff, &first);

  o.put("{\"v\":1,\"time_utc\":");
  o.str(m.timeUtc);
  o.put(",\"sim\":\"MSFS2024\",\"aircraft\":{\"title\":");
  o.str(m.title);
  o.put(",\"atc_model\":");
  o.str(m.atcModel);
  o.put("},\"airport\":");
  if (m.airport && *m.airport) o.str(m.airport); else o.put("null");
  o.put(",\"runway\":");
  if (haveRunway) {
    o.str(first.ident);
    o.put(",\"runway_length_ft\":%.0f,\"runway_width_ft\":%.0f,\"threshold_displaced_ft\":%.0f",
          first.lengthFt, first.widthFt, first.thresholdFt);
  } else {
    o.put("null");
  }
  o.put(",\"touch_and_go\":%s,\"contacts\":[", l.touchAndGo ? "true" : "false");
  for (int i = 0; i < l.count; i++) {
    const Contact& c = l.contacts[i];
    if (i) o.put(",");
    o.put("{\"t_s\":%.2f,\"air_before_s\":", c.tS);
    if (c.airBeforeS < 0) o.put("null"); else o.put("%.2f", c.airBeforeS);
    o.put(",\"g\":%.2f,\"accel_y_fps2\":%.1f,\"rate_fpm\":%.0f,\"rate_source\":\"%s\"",
          r2(c.g), r1(c.accelYFps2), r0(c.rateFpm), c.rateSource == RateSource::Touchdown ? "touchdown" : "vs");
    o.put(",\"pitch_deg\":%.1f,\"bank_deg\":%.1f,\"crab_deg\":%.1f", r1(c.pitchDeg), r1(c.bankDeg), r1(c.crabDeg));
    o.put(",\"ias_kt\":%.0f,\"gs_kt\":%.0f,\"headwind_kt\":%.0f,\"crosswind_kt\":%.0f",
          r0(c.iasKt), r0(c.gsKt), r0(c.headwindKt), r0(c.crosswindKt));
    o.put(",\"lat\":%.6f,\"lon\":%.6f", c.lat, c.lon);
    RunwayPoint p{};
    // Measured on the first contact's runway only, so a bounce onto a crossing runway
    // isn't reported against it. Off that runway's rectangle (the grass) reads null.
    if (haveRunway && runwayPoint(&m.runways[first.index], 1, c.lat, c.lon, c.headingTrue, kMaxHeadingDiff, &p))
      o.put(",\"past_threshold_ft\":%.0f,\"centreline_offset_ft\":%.0f", r0(p.pastThresholdFt), r0(p.offsetFt));
    else
      o.put(",\"past_threshold_ft\":null,\"centreline_offset_ft\":null");
    o.put("}");
  }
  o.put("],\"weight_kg\":%.0f,\"flaps_handle\":{\"index\":%d,\"positions\":%d},\"rollout_ft\":",
        l.weightKg, l.flapsIndex, l.flapsPositions);
  if (l.rolloutFt < 0) o.put("null"); else o.put("%.0f", l.rolloutFt);
  o.put(",\"sim_rate\":%g", l.simRate);
  o.put("}");
  return o.ok ? o.len : -1;
}

int stripJson(char* buf, int cap, const Landing& l) {
  Out o{buf, cap, 0};
  o.put("{\"g\":%.2f,\"rate_fpm\":%.0f,\"bounces\":%d}", r2(l.worstG()), l.worstRateFpm(), l.count - 1);
  return o.ok ? o.len : -1;
}

}  // namespace butter
