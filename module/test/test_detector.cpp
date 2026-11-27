// Scripted flights through the detector. Built and run by tools/build.ps1.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/detector.h"
#include "../src/record.h"

using namespace butter;

namespace {

constexpr double kHz = 60;
constexpr double kFtPerDeg = 60 * 6076.12;

struct Sim {
  Detector d;
  Frame f{};
  int closed = 0, dropped = 0, strips = 0, firsts = 0;
  Landing last{};

  Sim() {
    f.airplane = true;
    f.g = 1;
    f.headingTrue = f.trackTrue = 90;
    f.gsKt = f.iasKt = 140;
    f.simRate = 1;
    f.weightKg = 60000;
    f.flapsIndex = 4;
    f.flapsPositions = 5;
    f.lat = 0;
    f.lon = 0;
  }
  void frame() {
    // Move east at ground speed.
    f.lon += f.gsKt * 1.68781 / kHz / kFtPerDeg;
    f.t += 1 / kHz;
    Events e = d.step(f);
    closed += e.closed;
    dropped += e.dropped;
    strips += e.strip;
    firsts += e.firstContact;
    if (e.closed) last = d.landing();
  }
  void run(double s) { for (int i = 0; i < (int)(s * kHz); i++) frame(); }
  void fly(double s, double agl = 500, double vs = -700) {
    f.onGround = false;
    f.aglFt = agl;
    f.vsFpm = vs;
    run(s);
  }
  // Touch down: G spike peaking on the third frame, latch set on the second frame.
  void touch(double peakG, double latch) {
    f.onGround = true;
    f.aglFt = 0;
    const double g[] = {1.1, peakG * 0.8, peakG, peakG * 0.7, 1.05};
    for (int i = 0; i < 5; i++) {
      f.g = g[i];
      if (i == 1 && latch >= 0) f.touchdownFpm = latch;
      frame();
    }
    f.g = 1;
    f.vsFpm = 0;
  }
  void rollToStop() {
    f.onGround = true;
    while (f.gsKt > 5) { f.gsKt -= 4 / kHz * 2; frame(); }
  }
};

bool near(double a, double b, double tol = 0.01) { return fabs(a - b) <= tol; }

void normal() {
  Sim s;
  s.fly(30);
  s.touch(1.35, 142);
  s.rollToStop();
  assert(s.closed == 1 && s.dropped == 0 && s.firsts == 1);
  assert(s.strips == 1);
  assert(s.last.count == 1);
  assert(near(s.last.contacts[0].g, 1.35));
  assert(near(s.last.contacts[0].rateFpm, 142));
  assert(s.last.contacts[0].rateSource == RateSource::Touchdown);
  assert(!s.last.touchAndGo && s.last.rolloutFt > 1000);
}

void bounce() {
  Sim s;
  s.fly(30);
  s.touch(1.3, 142);
  s.run(0.3);
  s.fly(1.0, 5, -250);
  s.touch(1.6, 250);
  s.rollToStop();
  assert(s.closed == 1 && s.last.count == 2);
  assert(near(s.last.worstG(), 1.6));
  assert(near(s.last.contacts[1].rateFpm, 250));
  assert(near(s.last.contacts[1].airBeforeS, 1.0, 0.05));
  assert(s.strips == 2);
}

void staleLatchOnBounce() {
  Sim s;
  s.fly(30);
  s.touch(1.3, 142);
  s.run(0.3);
  s.fly(1.0, 5, -300);
  s.touch(1.5, -1);  // latch does not update
  s.rollToStop();
  assert(s.last.count == 2);
  assert(s.last.contacts[1].rateSource == RateSource::VerticalSpeed);
  assert(near(s.last.contacts[1].rateFpm, 300));
}

void staleLatchFromPreviousFlight() {
  Sim s;
  s.f.touchdownFpm = 500;  // left over from an earlier landing
  s.fly(30);
  s.f.onGround = true;
  s.f.aglFt = 0;
  s.frame();               // first frame on ground still reads 500
  s.f.touchdownFpm = 142;  // sim latches a frame later
  s.f.g = 1.2;
  s.run(0.1);
  s.rollToStop();
  assert(s.closed == 1 && near(s.last.contacts[0].rateFpm, 142));
}

// The sim latches on the gear touching, a frame before SIM ON GROUND turns true.
void latchBeforeOnGround() {
  Sim s;
  s.f.touchdownFpm = 500;  // left over from an earlier landing
  s.fly(30, 500, -150);
  s.f.aglFt = 0;
  s.f.touchdownFpm = 142;
  s.frame();               // still airborne, latch already new
  s.touch(1.3, -1);
  s.rollToStop();
  assert(s.closed == 1 && s.last.contacts[0].rateSource == RateSource::Touchdown);
  assert(near(s.last.contacts[0].rateFpm, 142));
}

void gearChatter() {
  Sim s;
  s.fly(30);
  s.touch(1.2, 120);
  s.fly(0.2, 1, 0);
  s.f.onGround = true;
  s.rollToStop();
  assert(s.closed == 1 && s.last.count == 1);
}

void touchAndGo() {
  Sim s;
  s.fly(30);
  s.touch(1.2, 120);
  s.run(3);
  s.fly(12, 300, 800);
  assert(s.closed == 1 && s.last.touchAndGo && s.last.rolloutFt < 0);
  s.fly(60, 800, -700);
  s.touch(1.25, 160);
  s.rollToStop();
  assert(s.closed == 2 && !s.last.touchAndGo && near(s.last.contacts[0].rateFpm, 160));
}

void spawnOnRunwayAndHops() {
  Sim s;
  s.f.onGround = true;
  s.run(10);
  s.fly(3, 20, 0);  // short hop, never armed
  s.f.onGround = true;
  s.f.touchdownFpm = 90;
  s.run(2);
  s.fly(8, 30, 0);  // long but low, never armed
  s.f.onGround = true;
  s.run(2);
  assert(s.firsts == 0 && s.closed == 0);
}

void slewMidRollout() {
  Sim s;
  s.fly(30);
  s.touch(1.2, 120);
  s.run(2);
  s.f.slew = true;
  s.run(1);
  s.f.slew = false;
  s.rollToStop();
  assert(s.dropped == 1 && s.closed == 0);
}

void pauseDuringGWindow() {
  Sim s;
  s.fly(30);
  s.f.onGround = true;
  s.f.aglFt = 0;
  s.f.g = 1.1;
  s.f.touchdownFpm = 130;
  s.frame();
  for (int i = 0; i < 600; i++) s.d.step(s.f);  // paused: same t
  s.f.g = 1.45;
  s.frame();
  s.f.g = 1;
  s.rollToStop();
  assert(s.closed == 1 && near(s.last.contacts[0].g, 1.45));
}

void teleportMidRollout() {
  Sim s;
  s.fly(30);
  s.touch(1.2, 120);
  s.run(2);
  s.f.lat += 1;  // 60 nm jump
  s.frame();
  s.rollToStop();
  assert(s.dropped == 1 && s.closed == 0);
}

void rewind() {
  Sim s;
  s.fly(30);
  s.touch(1.2, 120);
  s.run(2);
  s.f.t -= 20;
  s.frame();
  s.rollToStop();
  assert(s.dropped == 1 && s.closed == 0);
}

void stolSlowLanding() {
  Sim s;
  s.f.gsKt = s.f.iasKt = 35;
  s.fly(30, 200, -300);
  s.touch(1.15, 80);
  s.run(1.2);
  assert(s.closed == 0);  // 35 kt is above half of 35 kt: still rolling
  s.rollToStop();
  assert(s.closed == 1);
}

void zeroGroundSpeedAtContact() {
  Sim s;
  s.fly(30);
  s.f.gsKt = 0;  // a contact frame that reads 0 GS
  s.touch(1.2, 120);
  s.f.gsKt = 60;
  s.run(2);
  s.rollToStop();
  assert(s.closed == 1 && !s.last.touchAndGo);
}

void json() {
  Sim s;
  s.f.windFromDeg = 60;  // from ahead-left of heading 90
  s.f.windKt = 10;
  s.fly(30);
  s.touch(1.18, 142);
  s.rollToStop();
  const Contact& c = s.last.contacts[0];
  assert(c.headwindKt > 8 && c.crosswindKt < -4);  // crosswind from the left is negative

  // Runway: centre 1500 m east of the touchdown point, heading 090, 3000 m long,
  // so the west threshold sits right at the touchdown point.
  Runway rw{};
  rw.lat = c.lat;
  rw.lon = c.lon + 1500 * 3.28084 / kFtPerDeg;
  rw.headingTrue = 90;
  rw.lengthM = 3000;
  rw.widthM = 45;
  runwayIdent(9, 1, rw.primary);
  runwayIdent(27, 2, rw.secondary);
  assert(strcmp(rw.primary, "09L") == 0 && strcmp(rw.secondary, "27R") == 0);

  Meta m{"2026-11-27T18:42:05Z", "Test \"quoted\"", "A320", "LOWI", &rw, 1};
  char buf[4096];
  int n = landingJson(buf, sizeof buf, s.last, m);
  assert(n > 0);
  printf("%s\n", buf);
  assert(strstr(buf, "\"runway\":\"09L\""));
  assert(strstr(buf, "\"past_threshold_ft\":0,") || strstr(buf, "\"past_threshold_ft\":-0,") ||
         strstr(buf, "\"past_threshold_ft\":1,"));
  assert(strstr(buf, "\"title\":\"Test \\\"quoted\\\"\""));
  assert(strstr(buf, "\"g\":1.18") && strstr(buf, "\"rate_source\":\"touchdown\""));
  assert(landingJson(buf, 64, s.last, m) == -1);

  // A bounce onto a crossing runway is not measured against it.
  Runway two[2] = {rw, rw};
  two[1].lat = c.lat + 300 / kFtPerDeg;  // centred 300 ft north of touchdown: off 09L's 148 ft width
  two[1].lon = c.lon;
  two[1].headingTrue = 70;
  runwayIdent(7, 0, two[1].primary);
  Landing b = s.last;
  b.count = 2;
  b.contacts[1] = c;
  b.contacts[1].lat = two[1].lat;
  b.contacts[1].headingTrue = 75;  // within 30 degrees of both runways
  Meta mb = m;
  mb.runways = two;
  mb.runwayCount = 2;
  assert(landingJson(buf, sizeof buf, b, mb) > 0);
  const char* bounceRec = strstr(buf, "\"t_s\":") ? strstr(strstr(buf, "\"t_s\":") + 1, "\"t_s\":") : nullptr;
  assert(bounceRec && strstr(bounceRec, "\"past_threshold_ft\":null"));
  assert(strstr(buf, "\"runway\":\"09L\""));

  m.runways = nullptr;
  m.runwayCount = 0;
  n = landingJson(buf, sizeof buf, s.last, m);
  assert(n > 0 && strstr(buf, "\"runway\":null") && strstr(buf, "\"past_threshold_ft\":null"));
  n = stripJson(buf, sizeof buf, s.last);
  assert(strcmp(buf, "{\"g\":1.18,\"rate_fpm\":142,\"bounces\":0}") == 0);
}

}  // namespace

int main() {
  normal();
  bounce();
  staleLatchOnBounce();
  staleLatchFromPreviousFlight();
  latchBeforeOnGround();
  gearChatter();
  touchAndGo();
  spawnOnRunwayAndHops();
  slewMidRollout();
  pauseDuringGWindow();
  teleportMidRollout();
  rewind();
  stolSlowLanding();
  zeroGroundSpeedAtContact();
  json();
  printf("all detector checks passed\n");
  return 0;
}
