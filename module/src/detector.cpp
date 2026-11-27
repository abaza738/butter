#include "detector.h"

#include <math.h>

namespace butter {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kEarthFt = 20902231.0;  // mean radius
constexpr double kFtPerNm = 6076.12;
constexpr double kFtPerSecPerKt = 1.68781;
inline double rad(double d) { return d * kPi / 180.0; }
inline double maxd(double a, double b) { return a > b ? a : b; }
inline double mind(double a, double b) { return a < b ? a : b; }
}  // namespace

double distanceFt(double lat1, double lon1, double lat2, double lon2) {
  double dLat = rad(lat2 - lat1), dLon = rad(lon2 - lon1);
  double a = sin(dLat / 2) * sin(dLat / 2) + cos(rad(lat1)) * cos(rad(lat2)) * sin(dLon / 2) * sin(dLon / 2);
  return 2 * kEarthFt * atan2(sqrt(a), sqrt(1 - a));
}

double angleDiff(double a, double b) {
  double d = fmod(a - b, 360.0);
  if (d <= -180) d += 360;
  if (d > 180) d -= 360;
  return d;
}

double Landing::worstG() const {
  double w = 0;
  for (int i = 0; i < count; i++) w = maxd(w, contacts[i].g);
  return w;
}

double Landing::worstRateFpm() const {
  double w = 0;
  for (int i = 0; i < count; i++) w = maxd(w, contacts[i].rateFpm);
  return w;
}

double Detector::minVsSince(double t0) const {
  double m = 0;
  for (int i = 0; i < ringLen_; i++) {
    int k = (ringHead_ - 1 - i + kRing) % kRing;
    if (ringT_[k] < t0) break;
    m = mind(m, ringVs_[k]);
  }
  return m;
}

double Detector::latchAt(double t0) const {
  if (ringLen_ == 0) return -1;
  int k = 0;
  for (int i = 0; i < ringLen_; i++) {
    k = (ringHead_ - 1 - i + kRing) % kRing;
    if (ringT_[k] <= t0) break;
  }
  return ringLatch_[k];
}

Events Detector::drop() {
  Events e{};
  e.dropped = inLanding_;
  inLanding_ = false;
  gWindowOpen_ = false;
  armed_ = false;
  reachedAgl_ = false;
  airborneSince_ = -1;
  airSince_ = -1;
  return e;
}

void Detector::reset() {
  drop();
  havePrev_ = false;
  ringLen_ = 0;
}

void Detector::beginContact(const Frame& f, double airBefore) {
  Contact& c = landing_.contacts[landing_.count++];
  c = Contact{};
  c.tS = f.t - firstT_;
  c.airBeforeS = airBefore;
  c.g = f.g;
  c.accelYFps2 = f.accelYFps2;
  c.pitchDeg = f.pitchDeg;
  c.bankDeg = f.bankDeg;
  c.crabDeg = angleDiff(f.headingTrue, f.trackTrue);
  c.iasKt = f.iasKt;
  c.gsKt = f.gsKt;
  double w = rad(f.windFromDeg - f.headingTrue);
  c.headwindKt = f.windKt * cos(w);
  c.crosswindKt = f.windKt * sin(w);
  c.lat = f.lat;
  c.lon = f.lon;
  c.headingTrue = f.headingTrue;
  // Fallback rate: steepest sink in the lookback before contact.
  vsFallback_ = -minVsSince(f.t - c_.vsLookbackS);
  if (vsFallback_ < 0) vsFallback_ = 0;
  // The sim latches touchdown velocity at contact. What it read well before this
  // contact is stale (previous landing, or the previous bounce if it never updates).
  // Taken a lookback before, not the previous frame: the sim may latch on the gear
  // touching a frame or two before SIM ON GROUND turns true.
  latchBefore_ = latchAt(f.t - c_.vsLookbackS);
  ratePending_ = true;
  gWindowOpen_ = true;
  lastContactT_ = f.t;
  takeRate(f);
}

void Detector::takeRate(const Frame& f) {
  if (!ratePending_) return;
  if (f.touchdownFpm > 0 && f.touchdownFpm != latchBefore_) {
    Contact& c = landing_.contacts[landing_.count - 1];
    c.rateFpm = f.touchdownFpm;
    c.rateSource = RateSource::Touchdown;
    ratePending_ = false;
  }
}

void Detector::closeGWindow() {
  Contact& c = landing_.contacts[landing_.count - 1];
  if (ratePending_) {
    c.rateFpm = vsFallback_;
    c.rateSource = RateSource::VerticalSpeed;
    ratePending_ = false;
  }
  gWindowOpen_ = false;
}

Events Detector::step(const Frame& f) {
  Events e{};

  if (havePrev_) {
    double dt = f.t - prev_.t;
    if (dt < 0) {  // sim clock ran backwards: replay rewind or flight reload
      e = drop();
      prev_ = f;
      return e;
    }
    if (dt == 0) {  // paused
      prev_ = f;
      return e;
    }
    double moved = distanceFt(prev_.lat, prev_.lon, f.lat, f.lon);
    double allowed = (maxd(prev_.gsKt, f.gsKt) * 3 + 100) * f.simRate * kFtPerSecPerKt * dt;
    if (moved > 2 * kFtPerNm && moved > allowed) {  // teleport
      e = drop();
      prev_ = f;
      return e;
    }
  }
  havePrev_ = true;

  if (f.slew || !f.airplane) {
    e = drop();
    prev_ = f;
    return e;
  }

  ringT_[ringHead_] = f.t;
  ringVs_[ringHead_] = f.vsFpm;
  ringLatch_[ringHead_] = f.touchdownFpm;
  ringHead_ = (ringHead_ + 1) % kRing;
  if (ringLen_ < kRing) ringLen_++;

  if (!inLanding_) {
    if (!f.onGround) {
      if (airborneSince_ < 0) airborneSince_ = f.t;
      if (f.aglFt >= c_.armAglFt) reachedAgl_ = true;
      if (f.t - airborneSince_ >= c_.armAirborneS && reachedAgl_) armed_ = true;
    } else if (armed_) {
      inLanding_ = true;
      landing_ = Landing{};
      firstT_ = f.t;
      firstGs_ = f.gsKt;
      firstLat_ = f.lat;
      firstLon_ = f.lon;
      landing_.weightKg = f.weightKg;
      landing_.flapsIndex = f.flapsIndex;
      landing_.flapsPositions = f.flapsPositions;
      landing_.simRate = f.simRate;
      landing_.rolloutFt = -1;
      armed_ = false;
      reachedAgl_ = false;
      airborneSince_ = -1;
      airSince_ = -1;
      beginContact(f, -1);
      e.firstContact = true;
    } else {
      airborneSince_ = -1;
      reachedAgl_ = false;
    }
    prev_ = f;
    return e;
  }

  // In a landing.
  if (gWindowOpen_) {
    if (f.t - lastContactT_ <= c_.gWindowS) {
      Contact& c = landing_.contacts[landing_.count - 1];
      c.g = maxd(c.g, f.g);
      c.accelYFps2 = maxd(c.accelYFps2, f.accelYFps2);
      takeRate(f);
    } else {
      closeGWindow();
      e.strip = true;
    }
  }

  if (!f.onGround) {
    if (airSince_ < 0) airSince_ = f.t;
    if (f.aglFt >= c_.armAglFt) reachedAgl_ = true;
    if (f.t - airSince_ >= c_.touchAndGoAirS) {
      if (gWindowOpen_) closeGWindow();
      landing_.touchAndGo = true;
      landing_.rolloutFt = -1;
      inLanding_ = false;
      e.closed = true;
      // Keep counting this climb-out towards arming the next landing.
      airborneSince_ = airSince_;
      airSince_ = -1;
    }
  } else {
    if (airSince_ >= 0) {
      double air = f.t - airSince_;
      airSince_ = -1;
      if (air >= c_.bounceMinAirS && f.t - firstT_ <= c_.bounceWindowS && landing_.count < kMaxContacts) {
        if (gWindowOpen_) {
          closeGWindow();
          e.strip = true;
        }
        beginContact(f, air);
      }
    }
    reachedAgl_ = false;
    // Floor of 5 kt so a contact frame that reads ~0 GS can't leave the landing open forever.
    if (!gWindowOpen_ && f.gsKt < mind(c_.fullStopKt, maxd(5, firstGs_ / 2))) {
      landing_.rolloutFt = distanceFt(firstLat_, firstLon_, f.lat, f.lon);
      inLanding_ = false;
      e.closed = true;
    }
  }

  prev_ = f;
  return e;
}

}  // namespace butter
