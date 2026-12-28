// Just enough Arduino and ESP-IDF to build the real web.cpp, console_auth.cpp, mcp_server.cpp and
// mqtt_link.cpp on a PC for web_auth_test.cpp. No sockets, flash or radio.
#pragma once

#include <algorithm>
#include <cmath>
#include <ctype.h>
#include <functional>
#include <map>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <vector>

#define PROGMEM
#define PSTR(x) x
#define F(x) x
#define IRAM_ATTR
#define RTC_NOINIT_ATTR
#define pgm_read_byte(p) (*(const uint8_t *)(p))
using std::isfinite;
using std::isnan;

namespace host {
extern uint32_t now_ms;
extern bool wifi_up;
extern std::map<std::string, std::vector<uint8_t>> nvs;
extern bool nvs_fails;
extern uint32_t remote_ip;  // who is asking
extern bool radio_fails;
extern std::string radio_fault;
extern bool radio_started, width_changed_live;
extern bool ap_active;
extern uint32_t local_ip;
extern uint32_t sta_ip;
extern int width, mode, width_at_start, joined_width, joined_qdbm;
extern int tx_qdbm;
extern std::string country;
extern unsigned joins;
extern std::string joined;  // the network the station was last told to join
extern std::vector<uint8_t> spiffs, coredump;
extern bool dump_erase_fails;
struct Mqtt {
    unsigned inits = 0, starts = 0, stops = 0, enqueued = 0;
    bool running = false;
    std::string user, password;
    void (*event)(void *, const char *, int32_t, void *) = nullptr;
};
extern Mqtt mqtt;
}

inline uint32_t millis() { return host::now_ms; }
inline void delay(uint32_t ms) { host::now_ms += ms; }
inline void yield() {}

class String {
  public:
    std::string s;
    String() {}
    String(const char *v) : s(v ? v : "") {}
    String(const std::string &v) : s(v) {}
    explicit String(char v) : s(1, v) {}
    explicit String(int v) : s(std::to_string(v)) {}
    explicit String(unsigned v) : s(std::to_string(v)) {}
    explicit String(long v) : s(std::to_string(v)) {}
    explicit String(unsigned long v) : s(std::to_string(v)) {}
    unsigned length() const { return s.size(); }
    const char *c_str() const { return s.c_str(); }
    bool isEmpty() const { return s.empty(); }
    bool reserve(unsigned n) { s.reserve(n); return true; }
    char operator[](unsigned i) const { return i < s.size() ? s[i] : 0; }
    char charAt(unsigned i) const { return (*this)[i]; }
    bool equals(const String &o) const { return s == o.s; }
    bool equalsIgnoreCase(const String &o) const { return !strcasecmp(c_str(), o.c_str()); }
    bool startsWith(const String &o) const { return s.compare(0, o.s.size(), o.s) == 0; }
    bool endsWith(const String &o) const {
        return s.size() >= o.s.size() && s.compare(s.size() - o.s.size(), o.s.size(), o.s) == 0;
    }
    void remove(unsigned at) { if (at < s.size()) s.erase(at); }
    void remove(unsigned at, unsigned n) { if (at < s.size()) s.erase(at, n); }
    int indexOf(char c, unsigned from = 0) const { const auto i = s.find(c, from); return i == std::string::npos ? -1 : int(i); }
    int indexOf(const String &o, unsigned from = 0) const { const auto i = s.find(o.s, from); return i == std::string::npos ? -1 : int(i); }
    String substring(unsigned a) const { return a < s.size() ? String(s.substr(a)) : String(); }
    String substring(unsigned a, unsigned b) const { return a < s.size() && b > a ? String(s.substr(a, b - a)) : String(); }
    void replace(const String &from, const String &to) {
        if (from.s.empty()) return;
        for (size_t at = 0; (at = s.find(from.s, at)) != std::string::npos; at += to.s.size()) s.replace(at, from.s.size(), to.s);
    }
    void toLowerCase() { for (auto &c : s) c = char(tolower(uint8_t(c))); }
    long toInt() const { return atol(c_str()); }
    float toFloat() const { return float(atof(c_str())); }
    void trim() {
        const auto a = s.find_first_not_of(" \t\r\n");
        s = a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
    }
    String &operator+=(const String &o) { s += o.s; return *this; }
    String &operator+=(const char *o) { s += o; return *this; }
    String &operator+=(char o) { s += o; return *this; }
    bool operator==(const String &o) const { return s == o.s; }
    bool operator==(const char *o) const { return s == o; }
    bool operator!=(const String &o) const { return s != o.s; }
    bool operator!=(const char *o) const { return s != o; }
};
inline String operator+(const String &a, const String &b) { return String(a.s + b.s); }
inline String operator+(const String &a, const char *b) { return String(a.s + b); }
inline String operator+(const char *a, const String &b) { return String(a + b.s); }
inline String operator+(const String &a, char b) { return String(a.s + b); }
inline String operator+(const String &a, int b) { return String(a.s + std::to_string(b)); }
inline String operator+(const String &a, unsigned b) { return String(a.s + std::to_string(b)); }

class IPAddress {
    uint32_t v;

  public:
    IPAddress(uint32_t value = 0) : v(value) {}
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : v(a | b << 8 | c << 16 | uint32_t(d) << 24) {}
    operator uint32_t() const { return v; }
    bool operator==(const IPAddress &o) const { return v == o.v; }
    bool operator!=(const IPAddress &o) const { return v != o.v; }
    String toString() const {
        char t[16];
        snprintf(t, sizeof t, "%u.%u.%u.%u", unsigned(v & 255), unsigned(v >> 8 & 255), unsigned(v >> 16 & 255), unsigned(v >> 24));
        return t;
    }
};

struct HostSerial {
    int available() { return 0; }
    int read() { return -1; }
    int printf(const char *, ...) { return 0; }
    void println(const char * = "") {}
};
extern HostSerial Serial, Serial0;

struct HostEsp {
    uint32_t getFreeHeap() { return 100000; }
    uint32_t getMaxAllocHeap() { return 64000; }
    void restart() {}
};
extern HostEsp ESP;

class Preferences {
    std::string space;
    std::string key(const char *k) const { return space + "/" + k; }

  public:
    bool begin(const char *name, bool = false) { space = name; return true; }
    bool isKey(const char *k) { return host::nvs.count(key(k)) != 0; }
    bool remove(const char *k) { return !host::nvs_fails && host::nvs.erase(key(k)) != 0; }
    size_t getBytesLength(const char *k) { return isKey(k) ? host::nvs[key(k)].size() : 0; }
    size_t getBytes(const char *k, void *out, size_t cap) {
        if (!isKey(k) || host::nvs[key(k)].size() > cap) return 0;
        const auto &v = host::nvs[key(k)];
        memcpy(out, v.data(), v.size());
        return v.size();
    }
    size_t putBytes(const char *k, const void *data, size_t n) {
        if (host::nvs_fails) return 0;
        host::nvs[key(k)].assign(static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + n);
        return n;
    }
    size_t putBool(const char *k, bool v) { return putBytes(k, &v, sizeof v); }
    bool getBool(const char *k, bool fallback) {
        bool v;
        return getBytes(k, &v, sizeof v) == sizeof v ? v : fallback;
    }
    size_t putString(const char *k, const String &v) { return putBytes(k, v.c_str(), v.length()); }
    String getString(const char *k, const char *fallback = "") {
        if (!isKey(k)) return fallback;
        const auto &v = host::nvs[key(k)];
        return String(std::string(v.begin(), v.end()));
    }
};
