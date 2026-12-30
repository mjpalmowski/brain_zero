#pragma once
#include <stddef.h>
#include <stdint.h>

// Passive Instant Readout. A separate opt-in permits bounded use at a scheduled SOC hold.
namespace smartsolar {
constexpr unsigned SLOTS = 4;
constexpr int64_t STALE_US = 30000000;
constexpr int64_t CONTROL_US = 5000000;
struct Binding {
    uint8_t address[6] = {}; // canonical display order
    uint8_t key[16] = {};
    bool enabled() const;
};
struct Config {
    uint8_t version = 1;
    Binding slot[SLOTS];
    uint8_t scheduled = 0;
    bool valid() const;
    unsigned mask() const;
};
bool parse_binding(const char *address, const char *key, Binding &out);

struct Packet {
    uint8_t bytes[20]; // Victron manufacturer payload, excluding company ID
    int8_t rssi;
    int64_t received_us;
};
bool extract(const uint8_t *ad, size_t len, Packet &packet);
enum class Result : uint8_t { WAITING, KEY_MISMATCH, INVALID, GOOD };
struct Reading {
    int64_t received_us = 0;
    Result result = Result::WAITING;
    int8_t rssi = 0;
    uint8_t state = 255, error = 255;
    int16_t voltage_cv = 32767, current_da = 32767;
    uint16_t yield_ckwh = 65535, watts = 65535, load_da = 511;
    uint16_t counter = 0;
    bool advancing = false;
    bool fresh(int64_t now) const;
};
// The provider is mbedTLS on the controller. Accept only a configured owner's key.
using Decrypt = bool (*)(const uint8_t *key, const uint8_t *counter, const uint8_t *in, uint8_t *out);
Reading decode(const Binding &binding, const Packet &packet, Decrypt decrypt);
const char *stage(uint8_t code);
struct Summary {
    unsigned count=0, online=0, faults=0;
    int watts=-1, yield_ckwh=-1;
    bool scheduled=false;
    // Negative means at least one input is unqualified. Only the conservative
    // DC-side estimate crosses from the Arduino loop to the VE.Bus task.
    int dc_w=-1, low_cv=8000, high_cv=0;
    int64_t oldest_us=-1;
    int available(int64_t now, float battery_v) const {
        if (dc_w<0 || oldest_us<0 || now<oldest_us || now-oldest_us>=CONTROL_US ||
            !(battery_v>0 && low_cv>=battery_v*95 && high_cv<=battery_v*105)) return -1;
        return dc_w;
    }
};
struct Monitor {
    Reading slot[SLOTS];
    void accept(unsigned index, const Reading &sample);
    Summary summary(unsigned mask, int64_t now, bool scanning) const;
    size_t json(unsigned mask, int64_t now, bool scanning, char *out, size_t cap) const;
};
} // namespace smartsolar
