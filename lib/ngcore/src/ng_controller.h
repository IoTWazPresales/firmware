#pragma once
// The controller: owns the configuration, decides what every output does, and
// keeps alerts and history. No hardware access except through Hal.
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "ng_driver.h"
#include "ng_hal.h"
#include "ng_util.h"

namespace ng {

struct Range { float lo = NAN, hi = NAN; };

struct Area {
  std::string id, name;
  std::string crop, stage;       // crop template and stage id, empty = none
  uint32_t stageStart = 0;       // epoch
  bool autoAdvance = true;       // move to the next stage after its number of days
  std::map<std::string, Range> targets;  // overrides on top of the crop stage
  std::map<std::string, std::string> agg;  // quantity -> avg|min|max
  float leafOffset = -2;         // leaf minus air temperature, for VPD
  float cutoutTemp = 40;         // lights and heaters are cut above this
  // runtime
  float dli = 0; int dliDay = 0; uint64_t dliMs = 0;
};

struct SensorVal { float v = NAN; uint64_t ms = 0; bool seen = false; double sum = 0; int n = 0; std::string bad; };

struct Sensor {
  std::string id, name, driver, area;
  Conn conn;
  uint32_t intervalS = 10;
  uint32_t staleS = 0;           // 0 = automatic
  bool enabled = true;
  bool autoAdded = false;
  std::map<std::string, std::vector<std::pair<float, float>>> cal;  // value id -> {measured, true}
  // runtime
  DriverPtr drv;
  DriverState state;
  std::map<std::string, SensorVal> vals;
  uint64_t nextMs = 0, lastOkMs = 0, addedMs = 0;
  uint32_t reads = 0, fails = 0, failsInRow = 0;
  std::string error;
  int rssi = 0; bool hasRssi = false;
  uint32_t stale() const;
};

enum class Mode { Auto, On, Off };

static constexpr float OUTPUT_MAX_AMPS = 5;   // the outputs on the board have a 5 A fuse
// One dimmable channel of a light: a colour on a PWM output or on a 0-10 V output of this board
struct Lamp { std::string colour = "white"; uint8_t ch = 0; float most = 1; float now = 0, sent = -1; };
using Mix = std::map<std::string, float>;                      // colour -> 0..1
struct Output {
  std::string id, name, type = "other";  // pump valve light fan heater cooler humidifier dehumidifier doser other
  std::string node;              // empty = on this board, else a relay board id
  uint8_t ch = 0;
  std::vector<std::string> areas;
  uint32_t maxOnS = 0;           // longest single run, 0 = no limit
  uint32_t minOnS = 0, minOffS = 0;
  uint32_t dailyMaxS = 0;
  std::vector<std::string> follows;   // runs whenever one of these is on (shared pump behind valves)
  std::vector<std::string> notWith;   // never on together with these
  float maxAmps = NAN, minAmps = NAN;
  bool enabled = true;
  // lights with dimmable channels
  std::vector<Lamp> lamps;
  std::string mix = "stage";     // stage (follows the crop) | seedling | veg | flower | full | own
  Mix own;
  bool heatDim = true;           // dim before the area gets so hot that the light is cut
  // runtime
  float cool = 1; std::string mixNow; uint64_t lampsSent = 0;
  Mode mode = Mode::Auto; float manualLevel = 1; uint64_t manualUntil = 0; std::string manualBy;
  bool on = false; float level = 0; uint64_t since = 0; bool everOn = false;
  std::string reason = "Starting up";
  std::string trip;              // non-empty = locked off until someone resets it
  double onTodayS = 0;
  float amps = NAN; int overCount = 0;
  bool reachable = true; uint64_t lastSend = 0;
  bool sent = false; float sentLevel = -1;
};

struct Cond { std::string q; bool above = true; float value = 0; bool target = false; };  // target: compare with the crop's lowest (above) or highest (below) value

struct Rule {
  std::string id, name, area, output;
  std::string type = "threshold";  // threshold | dose | light | interval | times
  bool enabled = true;
  bool block = false;              // instead of asking for the output, forbid it
  float level = 1;
  // threshold and dose
  std::string quantity, sensor;    // sensor = "sensorId.valueId" to use one sensor instead of the area
  bool below = true;               // act when the value drops below / rises above
  float on = NAN, off = NAN;
  bool useTarget = false;          // take the limits from the area's crop stage
  std::string onLoss = "off";      // off | hold | cycle
  uint32_t runS = 30, everyS = 3600;  // dose length + soak time, interval, or the loss cycle
  uint32_t maxPerDay = 0;
  // light and times
  int start = 360; float hours = 18; float dliStop = NAN;
  uint32_t fadeM = 0;              // light: sunrise and sunset, minutes each
  std::vector<int> times;          // minutes after midnight
  uint8_t days = 0x7F;             // bit 0 = Sunday
  int winFrom = -1, winTo = -1;    // optional time window for every type
  std::string when;                // "", "day" or "night" (are the area's lights on?)
  std::vector<Cond> conds;
  // runtime
  float give = 1;                  // the level it asks for at this moment
  bool active = false; std::string status;
  uint64_t phaseUntil = 0; int phase = 0;  // dose: 0 idle, 1 dosing, 2 waiting
  uint64_t lostSince = 0;
  uint32_t dosesToday = 0; bool maxed = false;
};

struct Alert {
  std::string key, text, severity, area;  // severity: critical | warning | info
  uint32_t sinceEpoch = 0; uint64_t sinceMs = 0;
  bool acked = false, live = false;
};

struct Found {               // something seen on a bus or by radio that is not set up yet
  Bus bus; Conn conn; std::string name; int rssi = 0;
  std::vector<std::string> drivers; bool sure = false;
  Bytes payload; uint64_t seenMs = 0;
};

struct Settings {
  std::string name = "NeuroGrow", tz = "SAST-2", webhook, pushKey;
  bool autoSetup = true;
  float latitude = NAN, longitude = NAN;
};

struct User { std::string name, role, salt, hash; };  // role: admin | operator | viewer

struct Stage { std::string id, name; int days = 0; float lightHours = NAN, dli = NAN; std::map<std::string, Range> targets; };
struct Crop { std::string id, name, group, note; std::vector<Stage> stages; bool builtin = false; std::string json; };

class History;
class Wireless;

const Mix* builtinMix(const std::string& name);
extern const char* const kColours[];
extern const size_t kColourCount;

class Controller {
 public:
  explicit Controller(Hal& h);
  ~Controller();
  void begin();                 // loads config, everything off
  void tick();                  // call about once per second from the control task
  bool pollSensors();           // call from the sensor task; reads at most one sensor. false = nothing due
  void runScan();               // call from the sensor task when scanWanted
  bool scanWanted() const { return _scanWanted; }

  // Wireless readings. Returns true when the device belongs to a configured sensor.
  struct RadioMeta { std::string name; int rssi = 0; int fport = 0; int company = -1; std::string service; };
  bool ingest(Bus bus, const std::string& dev, const Bytes& payload, const RadioMeta& meta);
  bool ingestJson(const std::string& dev, JsonVariantConst j);

  // --- used by the API; take the lock first ---
  std::recursive_mutex mx;
  Hal& hal;
  std::vector<Area> areas;
  std::vector<Sensor> sensors;
  std::vector<Output> outputs;
  std::vector<Rule> rules;
  std::vector<Crop> crops;
  std::vector<User> users;
  std::map<std::string, DriverPtr> drivers;
  std::vector<Alert> alerts;
  std::vector<Found> found;
  Settings settings;
  bool safeMode = false;
  bool scanning = false; std::string scanNote; uint32_t scanEpoch = 0;
  std::unique_ptr<History> history;
  std::unique_ptr<Wireless> wireless;

  Area* area(const std::string& id);
  Sensor* sensor(const std::string& id);
  Output* output(const std::string& id);
  Rule* rule(const std::string& id);
  const Crop* crop(const std::string& id) const;
  const Stage* stage(const Area&) const;

  // Current value of a quantity in an area, or false when no fresh sensor provides it
  bool measure(const Area&, const std::string& q, float& v) const;
  bool target(const Area&, const std::string& q, Range&) const;   // includes the night variant
  bool isDay(const Area&) const;
  bool sensorValue(const std::string& ref, float& v) const;
  std::map<std::string, float> measures(const Area&) const;

  // Each returns an error text, empty on success
  std::string upsert(const std::string& kind, JsonObjectConst j, std::string& id);
  std::string remove(const std::string& kind, const std::string& id);
  std::string mixFor(const Output& o);          // the mix in use, with "stage" worked out
  std::string setMode(const std::string& outputId, const std::string& mode, int seconds, float level, const std::string& by);
  std::string resetTrip(const std::string& outputId, const std::string& by);
  std::string setStage(const std::string& areaId, const std::string& crop, const std::string& stage, int daysIn);
  std::string applyBackup(JsonObjectConst j);
  void backup(JsonObject j) const;
  void dump(const std::string& kind, JsonArray out, bool runtime) const;
  void applyTz();
  void requestScan() { _scanWanted = true; }
  void leaveSafeMode();

  void alert(const std::string& key, bool active, const char* severity, const std::string& text, const std::string& area = "");
  void event(const std::string& who, const std::string& what);
  void save(const std::string& kind);
  void saveState();
  std::string pathOf(const std::string& kind) const { return "/cfg/" + kind + ".json"; }

 private:
  void load();
  void evalRules();
  bool evalRule(Rule&, uint64_t now);
  void applyOutputs();
  void drive(Output&, bool on, float level, const std::string& why);
  void driveLamps(Output&);
  void watch();                 // alerts from sensors, areas, clock
  void newDay(const struct tm&);
  void storeReading(Sensor&, ReadResult&);
  void bindDrivers();
  void tryAutoAdd();
  void noteFound(Found f);

  bool _scanWanted = false, _storageBad = false;
  uint64_t _startMs = 0, _lastOn = 0, _lastTick = 0, _lastStateSave = 0, _lastHist = 0, _nextAutoScan = 0;
  int _day = 0;
  uint32_t _crashes = 0; bool _stableSaved = false;
  std::map<std::string, uint64_t> _outOfRange;
};

bool parseCrop(const std::string& json, Crop& out, std::string& err);
extern const char* const kBuiltinCrops[];
extern const size_t kBuiltinCropCount;
float vpdKpa(float airC, float rh, float leafC);

}  // namespace ng
