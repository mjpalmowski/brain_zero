// Enough Arduino to run the WebServer library's real Parsing.cpp on a PC (parser_test.cpp).
#pragma once
#include "../web_stubs/host.h"

#include <stdexcept>

typedef const char *PGM_P;
typedef bool boolean;
class __FlashStringHelper;
#define FPSTR(x) (x)
#define log_v(...) do {} while (0)
#define log_e(...) do {} while (0)
#define log_i(...) do {} while (0)

struct Hung : std::runtime_error {
    Hung() : std::runtime_error("the parser did not return") {}
};

class WiFiClient {
  public:
    std::string in;
    size_t at = 0;
    bool closes = true;  // false: the peer goes silent but keeps the connection open
    unsigned long idle_reads = 0;

    void tick() {
        host::now_ms += 25;
        if (++idle_reads > 40000) throw Hung();
    }
    int read() {
        if (at < in.size()) return uint8_t(in[at++]);
        tick();
        return -1;
    }
    int available() {
        if (at < in.size()) return int(in.size() - at);
        tick();
        return 0;
    }
    uint8_t connected() { return at < in.size() || !closes; }
    String readStringUntil(char end) {
        String out;
        const uint32_t from = host::now_ms;
        for (;;) {
            const int b = read();
            if (b < 0) {
                if (closes || host::now_ms - from > 1000) break;
                continue;
            }
            if (char(b) == end) break;
            out += char(b);
        }
        return out;
    }
    size_t readBytes(char *out, size_t n) {
        size_t i = 0;
        for (; i < n && at < in.size(); ++i) out[i] = in[at++];
        return i;
    }
    size_t readBytes(uint8_t *out, size_t n) { return readBytes(reinterpret_cast<char *>(out), n); }
    void flush() {}
    size_t write(const char *, size_t n) { return n; }
    size_t write_P(const char *, size_t n) { return n; }
};

class WiFiServer {
  public:
    WiFiServer(int = 80) {}
    WiFiServer(IPAddress, int) {}
};
