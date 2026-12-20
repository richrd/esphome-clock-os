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

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace clockos_colmi_ring {

static constexpr uint8_t CMD_SET_TIME = 0x01;
static constexpr uint8_t CMD_BATTERY = 0x03;
static constexpr uint8_t CMD_REAL_TIME = 0x69;       // data: [type, action]
static constexpr uint8_t CMD_REAL_TIME_STOP = 0x6A;  // data: [type, 0, 0]

static constexpr uint8_t ACTION_START = 0x01;

static constexpr uint8_t TYPE_HEART_RATE = 0x01;
static constexpr uint8_t TYPE_SPO2 = 0x03;

// A measurement ends after this many good readings, or after the timeout
static constexpr int SAMPLES_WANTED = 6;
static constexpr uint32_t MEASURE_TIMEOUT_MS = 45000;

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

// Time is sent as UTC, in BCD. The last byte picks the ring's language (1 = English).
inline std::vector<uint8_t> set_time_packet(int year, int month, int day, int hour, int minute, int second) {
  return packet(CMD_SET_TIME,
                {bcd(year % 100), bcd(month), bcd(day), bcd(hour), bcd(minute), bcd(second), 0x01});
}

inline std::vector<uint8_t> battery_packet() { return packet(CMD_BATTERY); }

inline std::vector<uint8_t> start_packet(uint8_t type) { return packet(CMD_REAL_TIME, {type, ACTION_START}); }

inline std::vector<uint8_t> stop_packet(uint8_t type) { return packet(CMD_REAL_TIME_STOP, {type, 0, 0}); }

struct State {
  bool page_open = false;   // the page has the ring client enabled
  int battery = -1;         // percent, -1 = unknown
  bool charging = false;

  uint8_t measuring = 0;    // reading type being measured, 0 = none
  int samples = 0;          // good readings in the current measurement
  uint32_t measure_started_ms = 0;
  int error = 0;            // error code from the last reading (0 = none)

  int heart_rate = 0;       // last good reading, 0 = none yet
  int spo2 = 0;
};

inline State &state() {
  static State s;
  return s;
}

// What a notification changed, so the YAML can publish to sensors
enum class Update { NONE, BATTERY, HEART_RATE, SPO2, ERROR };

inline Update on_notify(const uint8_t *data, size_t len) {
  if (len < 16) return Update::NONE;
  State &s = state();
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

inline void end_measure() { state().measuring = 0; }

inline void reset_connection() {
  State &s = state();
  s.battery = -1;
  s.charging = false;
  s.measuring = 0;
}

}  // namespace clockos_colmi_ring
