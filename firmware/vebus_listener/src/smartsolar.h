#pragma once
#include <stddef.h>
#include <stdint.h>

// Passive SmartSolar Instant Readout only. These measurements never enter ESS.
namespace smartsolar {
constexpr unsigned SLOTS = 4;
constexpr int64_t STALE_US = 30000000;
struct Binding {
    uint8_t address[6] = {}; // canonical display order
    uint8_t key[16] = {};
    bool enabled() const;
};
struct Config {
    uint8_t version = 1;
    Binding slot[SLOTS];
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
    bool fresh(int64_t now) const;
};
// The provider is mbedTLS on the controller. Accept only a configured owner's key.
using Decrypt = bool (*)(const uint8_t *key, const uint8_t *counter, const uint8_t *in, uint8_t *out);
Reading decode(const Binding &binding, const Packet &packet, Decrypt decrypt);
const char *stage(uint8_t code);
struct Monitor {
    Reading slot[SLOTS];
    size_t json(unsigned mask, int64_t now, bool scanning, char *out, size_t cap) const;
};
} // namespace smartsolar
