#pragma once

// Tools > Colmi Ring: protocol helpers and shared state for the Colmi R0x/R10
// smart ring, used by colmi_ring.yaml (BLE writes and notifications) and the
// page lambda (colmi_ring.cpp). Everything runs on the main loop, so no locking.
//
// Protocol (community reverse-engineered: tahnok/colmi_r02_client, Gadgetbridge):
//   * Service 6E40FFF0-B5A3-F393-E0A9-E50E24DCCA9E; write commands to 6E400002-...,
//     replies arrive as notifications on 6E400003-...
//   * Every packet is 16 bytes: [command, 14 data bytes, checksum], where the
//     checksum is the low byte of the sum of the first 15 bytes.
//   * A reply has the command byte of its request; bit 7 set means an error.
//   * The ring's clock runs on local time (as Gadgetbridge sets it), so its
//     days start at local midnight.
//   * Larger history (sleep) uses a second service, DE5BF728-D711-4E47-AF26-65E3012A5DC7:
//     a raw request (no padding or checksum) is written to DE5BF72A-..., and the
//     reply comes back on DE5BF729-..., split over several notifications:
//     [0xBC, type, length uint16 LE, 2 more bytes, then `length` bytes of data].
//     Sleep and skin temperature both come this way.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace clockos_colmi_ring {

static constexpr uint8_t CMD_SET_TIME = 0x01;
static constexpr uint8_t CMD_BATTERY = 0x03;
static constexpr uint8_t CMD_HR_LOG = 0x15;          // data: local midnight, uint32 LE
static constexpr uint8_t CMD_ACTIVITY = 0x43;        // data: [days ago, 0x0F, 0x00, 0x5F, 0x01]
static constexpr uint8_t CMD_REAL_TIME = 0x69;       // data: [type, action]
static constexpr uint8_t CMD_REAL_TIME_STOP = 0x6A;  // data: [type, 0, 0]

static constexpr uint8_t ACTION_START = 0x01;

static constexpr uint8_t TYPE_HEART_RATE = 0x01;
static constexpr uint8_t TYPE_SPO2 = 0x03;

// A measurement ends after this many good readings, or after the timeout
static constexpr int SAMPLES_WANTED = 6;
static constexpr uint32_t MEASURE_TIMEOUT_MS = 45000;

// The heart-rate log has one byte per 5 minutes of the day (0 = no reading)
static constexpr int HR_LOG_MINUTES = 5;
static constexpr int HR_LOG_SLOTS = 24 * 60 / HR_LOG_MINUTES;

inline std::vector<uint8_t> packet(uint8_t command, std::initializer_list<uint8_t> data = {}) {
  std::vector<uint8_t> p(16, 0);
  p[0] = command;
  size_t i = 1;
  for (uint8_t b : data) {
    if (i > 14) break;
    p[i++] = b;
  }
  uint32_t sum = 0;
  for (size_t j = 0; j < 15; j++) sum += p[j];
  p[15] = (uint8_t) (sum & 0xFF);
  return p;
}

inline uint8_t bcd(int v) { return (uint8_t) (((v / 10) % 10) << 4 | (v % 10)); }
inline int from_bcd(uint8_t b) { return (b >> 4) * 10 + (b & 0x0F); }

// Days from 1970-01-01 to a civil date (Howard Hinnant's algorithm)
inline int32_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// Local time, in BCD. The last byte picks the ring's language (1 = English).
inline std::vector<uint8_t> set_time_packet(int year, int month, int day, int hour, int minute, int second) {
  return packet(CMD_SET_TIME,
                {bcd(year % 100), bcd(month), bcd(day), bcd(hour), bcd(minute), bcd(second), 0x01});
}

inline std::vector<uint8_t> battery_packet() { return packet(CMD_BATTERY); }

inline std::vector<uint8_t> start_packet(uint8_t type) { return packet(CMD_REAL_TIME, {type, ACTION_START}); }

inline std::vector<uint8_t> stop_packet(uint8_t type) { return packet(CMD_REAL_TIME_STOP, {type, 0, 0}); }

inline std::vector<uint8_t> activity_packet(uint8_t days_ago) {
  return packet(CMD_ACTIVITY, {days_ago, 0x0F, 0x00, 0x5F, 0x01});
}

// The day is named by its local midnight, counted as if local time were UTC
inline std::vector<uint8_t> hr_log_packet(int year, int month, int day) {
  const uint32_t ts = (uint32_t) days_from_civil(year, month, day) * 86400u;
  return packet(CMD_HR_LOG, {(uint8_t) ts, (uint8_t) (ts >> 8), (uint8_t) (ts >> 16), (uint8_t) (ts >> 24)});
}

static constexpr uint8_t BIG_DATA = 0xBC;
static constexpr uint8_t BIG_DATA_SLEEP = 0x27;
static constexpr uint8_t BIG_DATA_TEMPERATURE = 0x25;

// Request every night of sleep the ring has stored
inline std::vector<uint8_t> sleep_request() { return {BIG_DATA, BIG_DATA_SLEEP, 0x01, 0x00, 0xFF, 0x00, 0xFF}; }

// Request the stored skin temperature (the request bytes are as Gadgetbridge sends them)
inline std::vector<uint8_t> temperature_request() {
  return {BIG_DATA, BIG_DATA_TEMPERATURE, 0x01, 0x00, 0x3E, 0x81, 0x02};
}

// Skin temperature: one reading per half hour, 48 per day. A raw reading v
// means 20 + v / 10 degrees C; 0 = no reading.
static constexpr int TEMP_MINUTES = 30;
static constexpr int TEMP_SLOTS = 24 * 60 / TEMP_MINUTES;
inline float temp_celsius(uint8_t raw) { return 20.0f + raw / 10.0f; }

struct TempDay {
  bool valid = false;   // at least one reading
  int days_ago = 0;
  uint8_t raw[TEMP_SLOTS] = {};
  int min = 0, max = 0, latest = 0;  // raw readings, 0 = none
  int latest_slot = -1;
};

// Sleep stages as the ring reports them
static constexpr uint8_t STAGE_LIGHT = 2;
static constexpr uint8_t STAGE_DEEP = 3;
static constexpr uint8_t STAGE_REM = 4;
static constexpr uint8_t STAGE_AWAKE = 5;

static constexpr size_t MAX_SLEEP_STAGES = 96;
static constexpr size_t MAX_BIG_DATA = 2048;

struct SleepStage {
  uint8_t stage;
  uint8_t minutes;
};

// One night: start and end in minutes from midnight of the day it ended
// (start is negative when it began before midnight)
struct Night {
  bool valid = false;
  int days_ago = 0;  // 0 = ended today
  int start_min = 0;
  int end_min = 0;
  SleepStage stages[MAX_SLEEP_STAGES] = {};
  size_t stage_count = 0;
  int light = 0, deep = 0, rem = 0, awake = 0;  // minutes per stage

  int asleep() const { return light + deep + rem; }
};

// History sync: today's activity, then today's heart-rate log, then sleep,
// then skin temperature. A step that fails or times out is skipped and the
// next one still runs; the sync ends FAILED if any step failed.
enum class Sync : uint8_t { IDLE, ACTIVITY, HR_LOG, SLEEP, TEMPERATURE, DONE, FAILED };

struct State {
  bool page_open = false;   // the page has the ring client enabled
  bool remote = false;      // a measurement started from Home Assistant is running
  int battery = -1;         // percent, -1 = unknown
  bool charging = false;

  uint8_t measuring = 0;    // reading type being measured, 0 = none
  int samples = 0;          // good readings in the current measurement
  uint32_t measure_started_ms = 0;
  int error = 0;            // error code from the last reading (0 = none)

  uint8_t sample_values[SAMPLES_WANTED] = {};

  int heart_rate = 0;       // live reading while measuring, then the result; 0 = none yet
  int spo2 = 0;

  // ---- Today's history ----
  Sync sync = Sync::IDLE;
  bool synced = false;              // today's history has been read at least once
  int sync_errors = 0;              // steps of the running sync that failed
  int sync_year = 0, sync_month = 0, sync_day = 0;
  int sync_minute_of_day = 0;       // log slots after this are stale and ignored

  bool calories_x10 = false;        // newer firmware reports calories in tens
  uint32_t steps = 0;
  uint32_t calories = 0;            // small calories (cal); kcal = calories / 1000
  uint32_t distance_m = 0;

  uint8_t hr_log[HR_LOG_SLOTS] = {};
  int hr_log_packets = 0;           // total packets announced by the log's header

  // ---- Sleep ----
  bool sleep_synced = false;        // the ring answered the sleep request at least once
  bool sleep_unsupported = false;   // the ring has never answered it (no sleep service)
  Night night;                      // the most recent night
  std::vector<uint8_t> big_data;    // second-service reply being put back together
  size_t big_data_size = 0;         // its full size, header included

  // ---- Skin temperature ----
  bool temp_synced = false;         // the ring answered the temperature request at least once
  bool temp_unsupported = false;    // the ring didn't answer it (no sensor)
  TempDay temp;                     // the most recent day with readings
  uint32_t last_sync_ms = 0;        // when the last fully successful sync finished (0 = never)
};

inline State &state() {
  static State s;
  return s;
}

// What a notification changed, so the YAML can publish to sensors
enum class Update { NONE, BATTERY, HEART_RATE, SPO2, ERROR, ACTIVITY_DONE, HR_LOG_DONE, SLEEP_DONE,
                    TEMPERATURE_DONE, STEP_FAILED };

inline void step_failed();


inline Update on_activity(const uint8_t *data) {
  State &s = state();
  if (s.sync != Sync::ACTIVITY) return Update::NONE;
  if (data[1] == 0xFF) {  // nothing recorded today
    s.sync = Sync::HR_LOG;
    s.synced = true;
    return Update::ACTIVITY_DONE;
  }
  if (data[1] == 0xF0) {  // header
    s.calories_x10 = data[3] == 1;
    return Update::NONE;
  }
  // One record per 15 minutes: [year, month, day] in BCD, slot, packet index, packet count,
  // then calories, steps and distance (metres) as uint16 LE
  const bool today = 2000 + from_bcd(data[1]) == s.sync_year && from_bcd(data[2]) == s.sync_month &&
                     from_bcd(data[3]) == s.sync_day;
  if (today) {
    const uint32_t cal = data[7] | (data[8] << 8);
    s.calories += s.calories_x10 ? cal * 10 : cal;
    s.steps += data[9] | (data[10] << 8);
    s.distance_m += data[11] | (data[12] << 8);
  }
  if (data[5] + 1 >= data[6]) {
    s.sync = Sync::HR_LOG;
    s.synced = true;
    return Update::ACTIVITY_DONE;
  }
  return Update::NONE;
}

inline Update on_hr_log(const uint8_t *data) {
  State &s = state();
  if (s.sync != Sync::HR_LOG) return Update::NONE;
  const uint8_t index = data[1];
  if (index == 0xFF) {  // no log for today
    s.sync = Sync::SLEEP;
    s.synced = true;
    return Update::HR_LOG_DONE;
  }
  if (index == 0) {  // header: [2] = packet count, [3] = minutes per slot
    s.hr_log_packets = data[2];
    return Update::NONE;
  }
  // Packet 1 has the log's start time in bytes 2-5, then 9 readings;
  // later packets have 13 readings each
  const int first_byte = index == 1 ? 6 : 2;
  const int first_slot = index == 1 ? 0 : 9 + (index - 2) * 13;
  for (int i = first_byte; i < 15; i++) {
    const int slot = first_slot + (i - first_byte);
    if (slot >= HR_LOG_SLOTS) break;
    // The ring doesn't clear slots it hasn't reached yet: anything after now
    // is left over from an earlier day
    if (slot * HR_LOG_MINUTES > s.sync_minute_of_day) break;
    s.hr_log[slot] = data[i];
  }
  if (s.hr_log_packets > 0 && index + 1 >= s.hr_log_packets) {
    s.sync = Sync::SLEEP;
    s.synced = true;
    return Update::HR_LOG_DONE;
  }
  return Update::NONE;
}

// Sleep reply: [days in reply], then for each night: [days ago, night length,
// start uint16 LE, end uint16 LE (minutes after midnight), (stage, minutes)...],
// where the night length counts the start, end and stage bytes.
// Keeps the most recent night.
inline void parse_sleep(const uint8_t *data, size_t len) {
  State &s = state();
  s.night = Night();
  if (len < 7) return;  // no sleep stored
  const int nights = data[6];
  size_t i = 7;
  for (int n = 0; n < nights && i + 6 <= len; n++) {
    const int days_ago = data[i];
    const size_t night_len = data[i + 1];
    const int start = data[i + 2] | (data[i + 3] << 8);
    const int end = data[i + 4] | (data[i + 5] << 8);
    const size_t stages_from = i + 6;
    const size_t next = i + 2 + night_len;
    if (night_len < 4 || next > len) break;  // truncated or corrupt
    i = next;
    if (s.night.valid && days_ago >= s.night.days_ago) continue;  // older than the one we have

    Night night;
    night.valid = true;
    night.days_ago = days_ago;
    night.start_min = start > end ? start - 1440 : start;  // began before midnight
    night.end_min = end;
    for (size_t j = stages_from; j + 1 < next && night.stage_count < MAX_SLEEP_STAGES; j += 2) {
      const SleepStage st{data[j], data[j + 1]};
      if (st.minutes == 0) continue;
      night.stages[night.stage_count++] = st;
      switch (st.stage) {
        case STAGE_LIGHT: night.light += st.minutes; break;
        case STAGE_DEEP: night.deep += st.minutes; break;
        case STAGE_REM: night.rem += st.minutes; break;
        case STAGE_AWAKE: night.awake += st.minutes; break;
        default: break;
      }
    }
    s.night = night;
  }
}

// Temperature reply: for each day, oldest first: [days ago, 1 unknown byte
// (always 0x1E so far), then 48 half-hourly readings from midnight].
// Keeps the most recent day that has readings. Today's slots after now are
// ignored, in case the ring leaves old readings there (as it does in the HR log).
inline void parse_temperature(const uint8_t *data, size_t len) {
  State &s = state();
  s.temp = TempDay();
  const size_t day_len = 2 + TEMP_SLOTS;
  for (size_t i = 6; i + day_len <= len; i += day_len) {
    TempDay day;
    day.days_ago = data[i];
    if (s.temp.valid && day.days_ago >= s.temp.days_ago) continue;  // older than the one we have
    for (int slot = 0; slot < TEMP_SLOTS; slot++) {
      if (day.days_ago == 0 && slot * TEMP_MINUTES > s.sync_minute_of_day) break;
      const uint8_t v = data[i + 2 + slot];
      if (v == 0) continue;
      day.raw[slot] = v;
      day.valid = true;
      if (day.min == 0 || v < day.min) day.min = v;
      if (v > day.max) day.max = v;
      day.latest = v;
      day.latest_slot = slot;
    }
    if (day.valid) s.temp = day;
  }
}

// A notification from the second service. Pieces are joined until the whole
// reply has arrived; only sleep and temperature are requested, and only while syncing.
inline Update on_big_data(const uint8_t *data, size_t len) {
  State &s = state();
  if (s.sync != Sync::SLEEP && s.sync != Sync::TEMPERATURE) {
    s.big_data.clear();
    return Update::NONE;
  }
  if (s.big_data.empty()) {
    if (len < 6 || data[0] != BIG_DATA) return Update::NONE;
    s.big_data_size = 6 + (size_t) (data[2] | (data[3] << 8));
    if (s.big_data_size > MAX_BIG_DATA) return Update::NONE;
    s.big_data.reserve(s.big_data_size);
  }
  s.big_data.insert(s.big_data.end(), data, data + len);
  if (s.big_data.size() < s.big_data_size) return Update::NONE;

  const uint8_t type = s.big_data[1];
  Update u = Update::NONE;
  if (type == BIG_DATA_SLEEP && s.sync == Sync::SLEEP) {
    parse_sleep(s.big_data.data(), s.big_data_size);
    s.sleep_synced = true;
    s.sleep_unsupported = false;
    s.sync = Sync::TEMPERATURE;
    u = Update::SLEEP_DONE;
  } else if (type == BIG_DATA_TEMPERATURE && s.sync == Sync::TEMPERATURE) {
    parse_temperature(s.big_data.data(), s.big_data_size);
    s.temp_synced = true;
    s.temp_unsupported = false;
    s.sync = s.sync_errors > 0 ? Sync::FAILED : Sync::DONE;
    u = Update::TEMPERATURE_DONE;
  }
  s.big_data.clear();
  s.big_data.shrink_to_fit();
  return u;
}

inline Update on_notify(const uint8_t *data, size_t len) {
  if (len < 16) return Update::NONE;
  State &s = state();
  // Bit 7 set: the ring refused the request. Fail that step now rather than
  // waiting for its timeout.
  if (data[0] & 0x80) {
    const uint8_t cmd = data[0] & 0x7F;
    if ((cmd == CMD_ACTIVITY && s.sync == Sync::ACTIVITY) || (cmd == CMD_HR_LOG && s.sync == Sync::HR_LOG)) {
      step_failed();
      return Update::STEP_FAILED;
    }
    if (cmd == CMD_REAL_TIME && s.measuring != 0) {
      s.error = 0xFF;
      return Update::ERROR;
    }
    return Update::NONE;
  }
  switch (data[0]) {
    case CMD_BATTERY:
      s.battery = data[1];
      s.charging = data[2] != 0;
      return Update::BATTERY;

    case CMD_REAL_TIME: {
      const uint8_t type = data[1];
      const uint8_t err = data[2];
      const uint8_t value = data[3];
      if (type != s.measuring) return Update::NONE;  // late reading after a stop
      if (err != 0) {
        s.error = err;
        return Update::ERROR;
      }
      if (value == 0) return Update::NONE;  // still warming up
      if (s.samples < SAMPLES_WANTED) s.sample_values[s.samples] = value;
      s.samples++;
      if (type == TYPE_HEART_RATE) {
        s.heart_rate = value;
        return Update::HEART_RATE;
      }
      if (type == TYPE_SPO2) {
        s.spo2 = value;
        return Update::SPO2;
      }
      return Update::NONE;
    }

    case CMD_ACTIVITY:
      return on_activity(data);

    case CMD_HR_LOG:
      return on_hr_log(data);

    default:
      return Update::NONE;
  }
}

inline void begin_measure(uint8_t type, uint32_t now) {
  State &s = state();
  s.measuring = type;
  s.samples = 0;
  s.error = 0;
  s.measure_started_ms = now;
}

// True when the running measurement has enough readings, hit an error, or timed out
inline bool measure_finished(uint32_t now) {
  const State &s = state();
  if (s.measuring == 0) return false;
  return s.samples >= SAMPLES_WANTED || s.error != 0 || now - s.measure_started_ms > MEASURE_TIMEOUT_MS;
}

// How a measurement ended
struct Result {
  uint8_t type = 0;
  int value = 0;  // median of the readings, 0 = no reading
  int error = 0;  // error code from the ring, 0 = none
};

// Stop the running measurement and work out its result. The median of the
// readings, so one odd reading doesn't skew it. The result also becomes the
// value shown on the page.
inline Result end_measure() {
  State &s = state();
  Result r;
  r.type = s.measuring;
  r.error = s.error;
  const int n = std::min(s.samples, SAMPLES_WANTED);
  if (n > 0) {
    uint8_t sorted[SAMPLES_WANTED];
    std::copy(s.sample_values, s.sample_values + n, sorted);
    std::sort(sorted, sorted + n);
    r.value = n % 2 ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2] + 1) / 2;
    if (r.type == TYPE_HEART_RATE) s.heart_rate = r.value;
    if (r.type == TYPE_SPO2) s.spo2 = r.value;
  }
  s.measuring = 0;
  return r;
}

// Ring wanted connected: the page is open or Home Assistant asked for a reading
inline bool wanted() { return state().page_open || state().remote; }

// Start a history sync for the given local date and time of day
inline void begin_sync(int year, int month, int day, int hour, int minute) {
  State &s = state();
  s.sync = Sync::ACTIVITY;
  s.sync_year = year;
  s.sync_month = month;
  s.sync_day = day;
  s.sync_minute_of_day = hour * 60 + minute;
  s.calories_x10 = false;
  s.steps = 0;
  s.calories = 0;
  s.distance_m = 0;
  memset(s.hr_log, 0, sizeof(s.hr_log));
  s.hr_log_packets = 0;
  s.sync_errors = 0;
  s.big_data.clear();
}

// The last sync's data is for this date (the Today view and the stale check
// use it, so yesterday's steps aren't shown as today's after midnight)
inline bool synced_for(int year, int month, int day) {
  const State &s = state();
  return s.sync_year == year && s.sync_month == month && s.sync_day == day;
}

inline bool syncing() {
  const Sync v = state().sync;
  return v == Sync::ACTIVITY || v == Sync::HR_LOG || v == Sync::SLEEP || v == Sync::TEMPERATURE;
}

// The running step failed (an error reply or no reply): move on to the next
// step. A ring that has never answered the sleep or temperature request most
// likely doesn't have that data at all, so that is reported as unsupported
// rather than as a failure.
inline void step_failed() {
  State &s = state();
  s.big_data.clear();
  switch (s.sync) {
    case Sync::ACTIVITY:
      s.sync_errors++;
      s.sync = Sync::HR_LOG;
      return;
    case Sync::HR_LOG:
      s.sync_errors++;
      s.sync = Sync::SLEEP;
      return;
    case Sync::SLEEP:
      if (!s.sleep_synced) {
        // No sleep service: temperature comes over the same one, so skip it too
        s.sleep_unsupported = true;
        if (!s.temp_synced) s.temp_unsupported = true;
        s.sync = s.sync_errors > 0 ? Sync::FAILED : Sync::DONE;
        return;
      }
      s.sync_errors++;
      s.sync = Sync::TEMPERATURE;
      return;
    case Sync::TEMPERATURE:
      if (!s.temp_synced) {
        s.temp_unsupported = true;  // no sensor; earlier readings, if any, are kept
      } else {
        s.sync_errors++;
      }
      s.sync = s.sync_errors > 0 ? Sync::FAILED : Sync::DONE;
      return;
    default:
      return;
  }
}

// The step's wait ran out: fail it if it's still the one running
inline void timed_out(Sync step) {
  if (state().sync == step) step_failed();
}

// A step of the sync timed out: give up on the rest
inline void fail_sync() {
  state().sync = Sync::FAILED;
  state().big_data.clear();
}

// Lowest, highest and latest logged heart rate today (0 when there are none)
struct HrSummary {
  int min = 0, max = 0, latest = 0;
};

inline HrSummary hr_summary() {
  HrSummary r;
  for (uint8_t v : state().hr_log) {
    if (v == 0) continue;
    if (r.min == 0 || v < r.min) r.min = v;
    if (v > r.max) r.max = v;
    r.latest = v;
  }
  return r;
}

inline void reset_connection() {
  State &s = state();
  s.battery = -1;
  s.charging = false;
  s.measuring = 0;
  if (syncing()) s.sync = Sync::FAILED;
}

}  // namespace clockos_colmi_ring
