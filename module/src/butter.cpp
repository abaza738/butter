// Butter standalone WASM module: reads the sim every frame, runs the detector,
// looks up the runway, appends each landing to \work\landings.jsonl and tells
// the toolbar over CommBus. Everything sim-facing lives in this file.
#include <MSFS/MSFS.h>
#include <MSFS/MSFS_CommBus.h>
#include <MSFS/MSFS_WindowsTypes.h>
#include <SimConnect.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "detector.h"
#include "record.h"
#include "runway.h"

using namespace butter;

namespace {

const char* kFile = "\\work\\landings.jsonl";
constexpr double kNearestAirportFt = 5 * 6076.12;
constexpr int kMaxRunways = 64;
constexpr int kMaxCandidates = 4;  // nearest airports tried in turn for the runway touched

enum : DWORD { DEF_FRAME = 1, DEF_INFO, REQ_FRAME = 1, REQ_INFO, FAC_DEF = 1 };
// Each runway lookup gets its own request id, so a late reply to an older lookup is ignored.
constexpr DWORD kLookupBase = 1000;
constexpr double kLookupWaitS = 10;  // write the landing without runway data after this
enum : DWORD { EV_PAUSE = 1, EV_FLIGHT_LOADED, EV_AIRCRAFT_LOADED };

// Per-frame variables, all FLOAT64, read into a flat array in this order.
// ponytail: one table instead of a struct, so field order can never drift from the definition.
struct Var { const char* name; const char* unit; };
enum V {
  V_TIME, V_ON_GROUND, V_SLEW, V_TD_FPM, V_G, V_ACCEL_Y, V_VS, V_AGL, V_PITCH, V_BANK, V_HDG,
  V_VEL_X, V_VEL_Z, V_IAS, V_GS, V_WIND_DIR, V_WIND_KT, V_WEIGHT, V_FLAPS_IDX, V_FLAPS_POS,
  V_LAT, V_LON, V_SIM_RATE, V_COUNT
};
const Var kVars[V_COUNT] = {
  {"ABSOLUTE TIME", "seconds"},
  {"SIM ON GROUND", "bool"},
  {"IS SLEW ACTIVE", "bool"},
  {"PLANE TOUCHDOWN NORMAL VELOCITY", "feet per minute"},
  {"G FORCE", "GForce"},
  {"ACCELERATION BODY Y", "feet per second squared"},
  {"VERTICAL SPEED", "feet per minute"},
  {"PLANE ALT ABOVE GROUND", "feet"},
  {"PLANE PITCH DEGREES", "degrees"},
  {"PLANE BANK DEGREES", "degrees"},
  {"PLANE HEADING DEGREES TRUE", "degrees"},
  {"VELOCITY WORLD X", "feet per second"},
  {"VELOCITY WORLD Z", "feet per second"},
  {"AIRSPEED INDICATED", "knots"},
  {"GROUND VELOCITY", "knots"},
  {"AMBIENT WIND DIRECTION", "degrees"},
  {"AMBIENT WIND VELOCITY", "knots"},
  {"TOTAL WEIGHT", "kilograms"},
  {"FLAPS HANDLE INDEX", "number"},
  {"FLAPS NUM HANDLE POSITIONS", "number"},
  {"PLANE LATITUDE", "degrees"},
  {"PLANE LONGITUDE", "degrees"},
  {"SIMULATION RATE", "number"},
};

#pragma pack(push, 1)
struct Info {
  char title[256];
  char atcModel[32];
  char category[32];
};
// Facility data, in the order added in openFacilityDefinition().
struct FacRunway {
  double lat, lon;
  float heading, length, width;
  int primaryNumber, primaryDesignator, secondaryNumber, secondaryDesignator;
};
struct FacPavement { float length; };
#pragma pack(pop)

HANDLE sim = 0;
Detector detector;
bool paused = false;
Info info{};
bool airplane = true;

// Runway lookup for the landing in progress. The nearest airports (by reference point)
// are fetched in turn until one has a runway under the first contact: a heliport or
// small field beside a big airport can be nearer than the big airport's own point.
struct Candidate { char ident[16]; char region[8]; double ft; };
Candidate candidates[kMaxCandidates];
int candidateCount = 0, candidateAt = 0;
char airport[16] = "";
Runway runways[kMaxRunways];
int runwayCount = 0;
DWORD runwayUid[kMaxRunways];
int thresholdsSeen[kMaxRunways];
DWORD lookupId = 0;
bool lookupDone = true;

// A landing that closed while its runway lookup was still in flight.
bool savePending = false;
Landing pending{};
double pendingSince = 0;

char line[8192];

void log(const char* msg) { fprintf(stderr, "[Butter] %s\n", msg); }

void toJs(const char* event, const char* json, int len) {
  fsCommBusCall(event, json, (unsigned int)len + 1, FsCommBusBroadcast_JS);
}

void nowUtc(char out[32]) {
  time_t t = time(nullptr);
  struct tm* g = gmtime(&t);
  if (g) strftime(out, 32, "%Y-%m-%dT%H:%M:%SZ", g);
  else snprintf(out, 32, "unknown");
}

void lookUpRunways() {
  airport[0] = 0;
  runwayCount = 0;
  candidateCount = candidateAt = 0;
  static DWORD generation = 0;
  lookupId = kLookupBase + (++generation % 100000);
  lookupDone = false;
  SimConnect_RequestFacilitiesList_EX1(sim, SIMCONNECT_FACILITY_LIST_TYPE_AIRPORT, lookupId);
}

void saveLanding(const Landing& l) {
  char when[32];
  nowUtc(when);
  Meta m{when, info.title, info.atcModel, airport, runways, runwayCount};
  int n = landingJson(line, sizeof line, l, m);
  if (n < 0) { log("landing too large to write"); return; }
  FILE* f = fopen(kFile, "a");
  if (!f) { log("cannot open landings file"); }
  else {
    fwrite(line, 1, (size_t)n, f);
    fputc('\n', f);
    fclose(f);
  }
  toJs("butter.landing", line, n);
}

void flushPending() {
  if (!savePending) return;
  savePending = false;
  saveLanding(pending);
}

void onFrame(const double* v) {
  if (paused) return;
  Frame f{};
  f.t = v[V_TIME];
  f.onGround = v[V_ON_GROUND] != 0;
  f.slew = v[V_SLEW] != 0;
  f.airplane = airplane;
  f.touchdownFpm = fabs(v[V_TD_FPM]);
  f.g = v[V_G];
  f.accelYFps2 = v[V_ACCEL_Y];
  f.vsFpm = v[V_VS];
  f.aglFt = v[V_AGL];
  f.pitchDeg = -v[V_PITCH];  // sim gives nose up negative
  f.bankDeg = -v[V_BANK];    // ...and right wing down negative
  f.headingTrue = v[V_HDG];
  double vx = v[V_VEL_X], vz = v[V_VEL_Z];
  f.trackTrue = (vx * vx + vz * vz > 1) ? fmod(atan2(vx, vz) * 180 / 3.14159265358979 + 360, 360) : f.headingTrue;
  f.iasKt = v[V_IAS];
  f.gsKt = v[V_GS];
  f.windFromDeg = v[V_WIND_DIR];
  f.windKt = v[V_WIND_KT];
  f.weightKg = v[V_WEIGHT];
  f.flapsIndex = (int)v[V_FLAPS_IDX];
  f.flapsPositions = (int)v[V_FLAPS_POS];
  f.lat = v[V_LAT];
  f.lon = v[V_LON];
  f.simRate = v[V_SIM_RATE];

  Events e = detector.step(f);
  if (e.firstContact) {
    flushPending();  // the lookup below resets the runway list a waiting landing needs
    lookUpRunways();
  }
  if (e.strip) {
    int n = stripJson(line, sizeof line, detector.landing());
    if (n > 0) toJs("butter.strip", line, n);
  }
  if (e.closed) {
    if (lookupDone) saveLanding(detector.landing());
    else {
      savePending = true;
      pending = detector.landing();
      pendingSince = f.t;
    }
  }
  if (savePending && (f.t - pendingSince > kLookupWaitS || f.t < pendingSince)) flushPending();
}

void requestCandidate() {
  const Candidate& a = candidates[candidateAt];
  snprintf(airport, sizeof airport, "%s", a.ident);
  runwayCount = 0;
  SimConnect_RequestFacilityData(sim, FAC_DEF, lookupId, a.ident, a.region);
}

void finishLookup() {
  lookupDone = true;
  flushPending();
}

void onAirportList(SIMCONNECT_RECV_AIRPORT_LIST* list) {
  const Contact& c = detector.landing().contacts[0];
  for (DWORD i = 0; i < list->dwArraySize; i++) {
    const SIMCONNECT_DATA_FACILITY_AIRPORT& a = list->rgData[i];
    double d = distanceFt(c.lat, c.lon, a.Latitude, a.Longitude);
    if (d >= kNearestAirportFt) continue;
    // Insert into the nearest-first list, dropping the farthest when full.
    int k;
    if (candidateCount < kMaxCandidates) k = candidateCount++;
    else if (d < candidates[kMaxCandidates - 1].ft) k = kMaxCandidates - 1;
    else continue;
    while (k > 0 && candidates[k - 1].ft > d) { candidates[k] = candidates[k - 1]; k--; }
    snprintf(candidates[k].ident, sizeof candidates[k].ident, "%s", a.Ident);
    snprintf(candidates[k].region, sizeof candidates[k].region, "%s", a.Region);
    candidates[k].ft = d;
  }
  if (list->dwEntryNumber + 1 < list->dwOutOf) return;  // more packets to come (0-based)
  if (candidateCount) requestCandidate();
  else finishLookup();  // no airport within range: off-field landing
}

// One candidate's runways are in. Keep it if a runway is under the first contact,
// else try the next; none: the nearest airport, no runway.
void onCandidateDone() {
  const Contact& c = detector.landing().contacts[0];
  RunwayPoint p{};
  if (runwayPoint(runways, runwayCount, c.lat, c.lon, c.headingTrue, kMaxHeadingDiff, &p)) return finishLookup();
  if (++candidateAt < candidateCount) return requestCandidate();
  snprintf(airport, sizeof airport, "%s", candidates[0].ident);
  runwayCount = 0;
  finishLookup();
}

void onFacility(SIMCONNECT_RECV_FACILITY_DATA* fd) {
  if (fd->UserRequestId != lookupId) return;
  if (fd->Type == SIMCONNECT_FACILITY_DATA_RUNWAY && runwayCount < kMaxRunways) {
    const FacRunway* r = (const FacRunway*)&fd->Data;
    Runway& rw = runways[runwayCount];
    rw = Runway{};
    rw.lat = r->lat;
    rw.lon = r->lon;
    rw.headingTrue = r->heading;
    rw.lengthM = r->length;
    rw.widthM = r->width;
    runwayIdent(r->primaryNumber, r->primaryDesignator, rw.primary);
    runwayIdent(r->secondaryNumber, r->secondaryDesignator, rw.secondary);
    runwayUid[runwayCount] = fd->UniqueRequestId;
    thresholdsSeen[runwayCount] = 0;
    runwayCount++;
  } else if (fd->Type == SIMCONNECT_FACILITY_DATA_PAVEMENT) {
    // A runway's thresholds arrive after it as its children, primary first.
    for (int i = 0; i < runwayCount; i++) {
      if (runwayUid[i] != fd->ParentUniqueRequestId) continue;
      float len = ((const FacPavement*)&fd->Data)->length;
      if (thresholdsSeen[i]++ == 0) runways[i].primaryThresholdM = len;
      else runways[i].secondaryThresholdM = len;
      break;
    }
  }
}

void CALLBACK dispatch(SIMCONNECT_RECV* p, DWORD, void*) {
  switch (p->dwID) {
    case SIMCONNECT_RECV_ID_SIMOBJECT_DATA: {
      auto* d = (SIMCONNECT_RECV_SIMOBJECT_DATA*)p;
      if (d->dwRequestID == REQ_FRAME) onFrame((const double*)&d->dwData);
      else if (d->dwRequestID == REQ_INFO) {
        info = *(const Info*)&d->dwData;
        info.title[255] = info.atcModel[31] = info.category[31] = 0;
        airplane = strcmp(info.category, "Airplane") == 0;
      }
      break;
    }
    case SIMCONNECT_RECV_ID_EVENT_EX1:
    case SIMCONNECT_RECV_ID_EVENT: {
      auto* ev = (SIMCONNECT_RECV_EVENT*)p;
      if (ev->uEventID == EV_PAUSE) paused = ev->dwData != 0;
      else detector.reset();  // flight or aircraft loaded
      break;
    }
    case SIMCONNECT_RECV_ID_EVENT_FILENAME:
      detector.reset();
      break;
    case SIMCONNECT_RECV_ID_AIRPORT_LIST:
      if (((SIMCONNECT_RECV_FACILITIES_LIST*)p)->dwRequestID == lookupId)
        onAirportList((SIMCONNECT_RECV_AIRPORT_LIST*)p);
      break;
    case SIMCONNECT_RECV_ID_FACILITY_DATA_END:
      if (((SIMCONNECT_RECV_FACILITY_DATA_END*)p)->RequestId == lookupId && !lookupDone) onCandidateDone();
      break;
    case SIMCONNECT_RECV_ID_FACILITY_DATA:
      onFacility((SIMCONNECT_RECV_FACILITY_DATA*)p);
      break;
    case SIMCONNECT_RECV_ID_EXCEPTION: {
      auto* x = (SIMCONNECT_RECV_EXCEPTION*)p;
      char msg[96];
      snprintf(msg, sizeof msg, "SimConnect exception %u on packet %u, param %u",
               (unsigned)x->dwException, (unsigned)x->dwSendID, (unsigned)x->dwIndex);
      log(msg);
      break;
    }
    default:
      break;
  }
}

// History page for the panel: {"offset":0,"count":20} -> newest-first array of landings.
void onHistoryRequest(const char* raw, unsigned int rawSize, void*) {
  char args[128];
  unsigned int n = raw ? (rawSize < sizeof args - 1 ? rawSize : sizeof args - 1) : 0;
  if (n) memcpy(args, raw, n);
  args[n] = 0;
  int offset = 0, count = 20;
  const char* o = strstr(args, "\"offset\"");
  const char* c = strstr(args, "\"count\"");
  if (o && (o = strchr(o, ':'))) offset = atoi(o + 1);
  if (c && (c = strchr(c, ':'))) count = atoi(c + 1);
  if (offset < 0) offset = 0;
  if (count < 1 || count > 50) count = 20;

  // ponytail: reads the whole file per page; fine to a few MB, index line offsets if history grows huge.
  char* data = nullptr;
  long size = 0;
  if (FILE* f = fopen(kFile, "rb")) {
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0) size = 0;
    data = (char*)malloc((size_t)size + 1);
    if (data) size = (long)fread(data, 1, (size_t)size, f);
    else size = 0;
    fclose(f);
  }
  constexpr size_t kTail = 32;  // room for "],"total":N}"
  size_t cap = 64 + kTail + (size_t)count * sizeof line;  // each line < sizeof line, plus a comma
  char* out = (char*)malloc(cap);
  if (!out) { free(data); return; }
  size_t len = (size_t)snprintf(out, cap, "{\"offset\":%d,\"landings\":[", offset);
  int skipped = 0, sent = 0, total = 0;
  if (data) {
    data[size] = 0;
    // Walk lines from the end: newest first. Lines that aren't one {...} record of at most
    // sizeof line (what the writer can produce) are skipped, so every counted line fits in cap.
    long end = size;
    while (end > 0) {
      long start = end - 1;
      while (start > 0 && data[start - 1] != '\n') start--;
      long n = end - start;
      while (n > 0 && (data[start + n - 1] == '\n' || data[start + n - 1] == '\r')) n--;
      if (n > 0 && n < (long)sizeof line && data[start] == '{' && data[start + n - 1] == '}') {
        total++;
        if (skipped < offset) skipped++;
        else if (sent < count) {
          if (sent++) out[len++] = ',';
          memcpy(out + len, data + start, (size_t)n);
          len += (size_t)n;
        }
      }
      end = start;
    }
  }
  len += (size_t)snprintf(out + len, cap - len, "],\"total\":%d}", total);
  toJs("butter.history", out, (int)len);
  free(out);
  free(data);
}

void openFacilityDefinition() {
  const char* fields[] = {
    "OPEN AIRPORT", "N_RUNWAYS", "OPEN RUNWAY",
    "LATITUDE", "LONGITUDE", "HEADING", "LENGTH", "WIDTH",
    "PRIMARY_NUMBER", "PRIMARY_DESIGNATOR", "SECONDARY_NUMBER", "SECONDARY_DESIGNATOR",
    "OPEN PRIMARY_THRESHOLD", "LENGTH", "CLOSE PRIMARY_THRESHOLD",
    "OPEN SECONDARY_THRESHOLD", "LENGTH", "CLOSE SECONDARY_THRESHOLD",
    "CLOSE RUNWAY", "CLOSE AIRPORT",
  };
  for (const char* f : fields) SimConnect_AddToFacilityDefinition(sim, FAC_DEF, f);
}

}  // namespace

extern "C" MSFS_CALLBACK void module_init(void) {
  if (FAILED(SimConnect_Open(&sim, "Butter", nullptr, 0, 0, 0))) {
    log("SimConnect_Open failed");
    return;
  }
  for (const Var& v : kVars)
    SimConnect_AddToDataDefinition(sim, DEF_FRAME, v.name, v.unit, SIMCONNECT_DATATYPE_FLOAT64);
  SimConnect_AddToDataDefinition(sim, DEF_INFO, "TITLE", nullptr, SIMCONNECT_DATATYPE_STRING256);
  SimConnect_AddToDataDefinition(sim, DEF_INFO, "ATC MODEL", nullptr, SIMCONNECT_DATATYPE_STRING32);
  SimConnect_AddToDataDefinition(sim, DEF_INFO, "CATEGORY", nullptr, SIMCONNECT_DATATYPE_STRING32);
  openFacilityDefinition();

  SimConnect_RequestDataOnSimObject(sim, REQ_FRAME, DEF_FRAME, SIMCONNECT_OBJECT_ID_USER, SIMCONNECT_PERIOD_SIM_FRAME);
  SimConnect_RequestDataOnSimObject(sim, REQ_INFO, DEF_INFO, SIMCONNECT_OBJECT_ID_USER, SIMCONNECT_PERIOD_SECOND,
                                    SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
  SimConnect_SubscribeToSystemEvent(sim, EV_PAUSE, "Pause_EX1");
  SimConnect_SubscribeToSystemEvent(sim, EV_FLIGHT_LOADED, "FlightLoaded");
  SimConnect_SubscribeToSystemEvent(sim, EV_AIRCRAFT_LOADED, "AircraftLoaded");
  SimConnect_CallDispatch(sim, dispatch, nullptr);

  fsCommBusRegister("butter.history.get", onHistoryRequest);
  log("module started");
}

extern "C" MSFS_CALLBACK void module_deinit(void) {
  fsCommBusUnregister("butter.history.get", onHistoryRequest);
  if (sim) SimConnect_Close(sim);
  sim = 0;
}
