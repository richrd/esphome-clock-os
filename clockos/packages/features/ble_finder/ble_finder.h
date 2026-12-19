#pragma once

// Tools > BLE Finder: table of nearby BLE devices, shared between the
// esp32_ble_tracker advertisement callback (ble_finder.yaml) and the page
// lambda (ble_finder.cpp). Both run on the main loop, so no locking needed.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace clockos_ble_finder {

struct Device {
  uint64_t address;
  std::string name;       // advertised name, printable ASCII only; may be empty
  float rssi;             // smoothed signal strength, dBm
  uint32_t last_seen_ms;  // millis() of the last advertisement
};

// Busy places (phones rotate random addresses) can show dozens of devices.
// Keep the table small; the weakest entry makes way for a stronger newcomer.
static constexpr size_t MAX_DEVICES = 24;
// Devices not heard from for this long drop off the list
static constexpr uint32_t STALE_MS = 15000;
// Weight of a new reading in the smoothed RSSI (higher reacts faster)
static constexpr float RSSI_ALPHA = 0.35f;

inline std::vector<Device> &devices() {
  static std::vector<Device> d;
  return d;
}

// True while the page has a scan running
inline bool &scanning() {
  static bool s = false;
  return s;
}

// Address being tracked (0 = none). Kept in the table even when stale.
inline uint64_t &target() {
  static uint64_t t = 0;
  return t;
}

inline Device *find(uint64_t address) {
  for (auto &d : devices()) {
    if (d.address == address) return &d;
  }
  return nullptr;
}

inline std::string clean_name(const std::string &raw) {
  std::string out;
  for (char c : raw) {
    if (c >= 32 && c < 127) out += c;
    if (out.size() >= 16) break;
  }
  return out;
}

inline void on_advertisement(uint64_t address, int rssi, const std::string &name, uint32_t now) {
  if (Device *d = find(address)) {
    d->rssi += RSSI_ALPHA * ((float) rssi - d->rssi);
    d->last_seen_ms = now;
    if (d->name.empty() && !name.empty()) d->name = clean_name(name);
    return;
  }

  auto &list = devices();
  if (list.size() >= MAX_DEVICES) {
    // Replace the weakest device (never the tracked one) if the newcomer is stronger
    auto weakest = list.end();
    for (auto it = list.begin(); it != list.end(); ++it) {
      if (it->address == target()) continue;
      if (weakest == list.end() || it->rssi < weakest->rssi) weakest = it;
    }
    if (weakest == list.end() || weakest->rssi >= (float) rssi) return;
    list.erase(weakest);
  }
  list.push_back({address, clean_name(name), (float) rssi, now});
}

inline void prune(uint32_t now) {
  auto &list = devices();
  list.erase(std::remove_if(list.begin(), list.end(),
                            [&](const Device &d) {
                              return d.address != target() && now - d.last_seen_ms > STALE_MS;
                            }),
             list.end());
}

inline void start() {
  devices().clear();
  target() = 0;
  scanning() = true;
}

inline void stop() {
  scanning() = false;
  target() = 0;
}

// Name if advertised, otherwise the MAC address
inline std::string label(const Device &d) {
  if (!d.name.empty()) return d.name;
  char buf[18];
  const uint64_t a = d.address;
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned) (a >> 40) & 0xFF,
           (unsigned) (a >> 32) & 0xFF, (unsigned) (a >> 24) & 0xFF, (unsigned) (a >> 16) & 0xFF,
           (unsigned) (a >> 8) & 0xFF, (unsigned) a & 0xFF);
  return buf;
}

// Signal strength mapped to 0..1 (-100 dBm or weaker = 0, -40 dBm or stronger = 1)
inline float strength(float rssi) {
  float s = (rssi + 100.0f) / 60.0f;
  return std::max(0.0f, std::min(1.0f, s));
}

}  // namespace clockos_ble_finder
