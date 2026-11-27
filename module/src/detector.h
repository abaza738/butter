// Touchdown, bounce and touch-and-go detection. Pure logic: no sim calls, so
// the same source runs in the WASM module and in the native test.
#pragma once

namespace butter {

// Thresholds. Times are sim seconds, so they hold at any frame rate.
struct Config {
  double armAirborneS = 5.0;    // continuously airborne before a touchdown counts
  double armAglFt = 50.0;       // ...and at least this high at some point while airborne
  double gWindowS = 1.0;        // peak G taken from contact to contact + this
  double bounceWindowS = 10.0;  // a re-contact this soon after the first is a bounce
  double bounceMinAirS = 0.4;   // shorter airborne blips are gear oscillation
  double touchAndGoAirS = 10.0; // airborne this long after a contact ends the landing
  double fullStopKt = 30.0;     // landing ends below min(this, half the first contact's GS)
  double vsLookbackS = 0.5;     // VS fallback window before contact
};

// One sim frame. Attitude already converted: pitch nose-up positive, bank right-wing-down positive.
struct Frame {
  double t;              // ABSOLUTE TIME, seconds
  bool onGround;
  bool slew;
  bool airplane;         // CATEGORY == Airplane
  double touchdownFpm;   // PLANE TOUCHDOWN NORMAL VELOCITY, latched by the sim, positive down
  double g;              // G FORCE
  double accelYFps2;     // ACCELERATION BODY Y
  double vsFpm;          // VERTICAL SPEED
  double aglFt;          // PLANE ALT ABOVE GROUND
  double pitchDeg, bankDeg;
  double headingTrue;    // PLANE HEADING DEGREES TRUE
  double trackTrue;      // ground track, degrees true
  double iasKt, gsKt;
  double windFromDeg, windKt;
  double weightKg;
  int flapsIndex, flapsPositions;
  double lat, lon;
  double simRate;
};

enum class RateSource { Touchdown, VerticalSpeed };

struct Contact {
  double tS;             // seconds after the first contact
  double airBeforeS;     // time airborne before this contact, -1 for the first
  double g, accelYFps2;  // peaks over the G window
  double rateFpm;        // positive down
  RateSource rateSource;
  double pitchDeg, bankDeg, crabDeg;
  double iasKt, gsKt, headwindKt, crosswindKt;
  double lat, lon, headingTrue;
};

constexpr int kMaxContacts = 8;

struct Landing {
  Contact contacts[kMaxContacts];
  int count;
  bool touchAndGo;
  double rolloutFt;      // -1 for a touch-and-go
  double weightKg;
  int flapsIndex, flapsPositions;
  double simRate;
  double worstG() const;
  double worstRateFpm() const;
};

// What the detector wants the outside world to know after a frame.
struct Events {
  bool firstContact;     // a landing just started (time to look up runways)
  bool strip;            // show / refresh the strip with the landing's worst figures
  bool closed;           // landing finished; `landing` holds it
  bool dropped;          // landing in progress discarded (slew, rewind, teleport, reload)
};

class Detector {
 public:
  explicit Detector(Config c = Config()) : c_(c) {}
  Events step(const Frame& f);
  void reset();                       // flight load / aircraft change
  const Landing& landing() const { return landing_; }

 private:
  Events drop();
  void beginContact(const Frame& f, double airBefore);
  void closeGWindow();
  void takeRate(const Frame& f);

  Config c_;
  bool havePrev_ = false;
  Frame prev_{};
  double airborneSince_ = -1;   // -1 when on ground
  bool reachedAgl_ = false;
  bool armed_ = false;

  bool inLanding_ = false;
  Landing landing_{};
  double firstT_ = 0, firstGs_ = 0, firstLat_ = 0, firstLon_ = 0;
  double lastContactT_ = 0;
  bool gWindowOpen_ = false;
  bool ratePending_ = false;
  double latchBefore_ = -1;      // latched touchdown value just before this contact, to spot a stale latch
  double vsFallback_ = 0;
  double airSince_ = -1;         // airborne since, during a landing

  // Ring of recent (t, vs, touchdown latch) for the VS fallback and the stale-latch
  // check. 0.5 s at even 240 fps fits.
  static constexpr int kRing = 128;
  double ringT_[kRing]{}, ringVs_[kRing]{}, ringLatch_[kRing]{};
  int ringHead_ = 0, ringLen_ = 0;
  double minVsSince(double t0) const;
  double latchAt(double t0) const;  // latch at the last frame at or before t0 (oldest held if none)
};

// Geometry helpers, shared with the module.
double distanceFt(double lat1, double lon1, double lat2, double lon2);
double angleDiff(double a, double b); // a - b wrapped to (-180, 180]

}  // namespace butter
