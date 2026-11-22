#include "security_log.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <memory>
#include <new>
#include <stdio.h>
#include <time.h>

namespace security_log {
namespace {
constexpr char KEY[] = "events";
constexpr uint32_t GAP_MS = 60000;
constexpr time_t CLOCK_SET = 1767225600;  // 2026-01-01
const char *const NAMES[] = {
    "", "password set", "password changed", "password and token reset at the service port", "signed in",
    "sign-in failed", "signed out", "API token created", "access refused", "Wi-Fi network changed",
    "MQTT settings changed", "settings change requested", "firmware change started", "firmware kept",
    "inverter settings write started"};
static_assert(sizeof NAMES / sizeof *NAMES == unsigned(Event::COUNT), "name every event");

struct Entry {
    uint32_t number, utc, uptime;
    uint16_t count;
    uint8_t event, spare;
};
struct Stored {
    uint32_t version = 1, total = 0;
    Entry entries[CAPACITY] = {};
};
Preferences store;
uint16_t waiting[2];
uint32_t written_ms[2];
bool written[2];

bool repeats(Event e) {
    return e == Event::SIGN_IN_FAILED || e == Event::ACCESS_REFUSED || e == Event::SETTINGS_CHANGED;
}
void load(Stored &log) {
    if (store.getBytesLength(KEY) != sizeof log || store.getBytes(KEY, &log, sizeof log) != sizeof log || log.version != 1)
        log = Stored();
}
}

void begin() { store.begin("seclog", false); }

void add(Event event, uint16_t count) {
    std::unique_ptr<Stored> log(new (std::nothrow) Stored());  // not on the stack, not in static RAM
    if (!log) return;
    load(*log);
    Entry *last = log->total ? &log->entries[(log->total - 1) % CAPACITY] : nullptr;
    // A repeat updates the newest entry, so that guessing passwords cannot push the history out.
    if (last && repeats(event) && last->event == uint8_t(event)) {
        last->count = last->count + count > 65535 ? 65535 : last->count + count;
    } else {
        last = &log->entries[log->total % CAPACITY];
        last->number = ++log->total;
        last->event = uint8_t(event);
        last->count = count;
    }
    const time_t now = time(nullptr);
    last->utc = now >= CLOCK_SET ? uint32_t(now) : 0;
    last->uptime = uint32_t(esp_timer_get_time() / 1000000);
    store.putBytes(KEY, log.get(), sizeof *log);
}

void soon(Event event) {
    uint16_t &n = waiting[event == Event::SETTINGS_CHANGED];
    if (n < 65535) ++n;
}

void poll(uint32_t now_ms) {
    for (unsigned i = 0; i < 2; ++i) {
        if (!waiting[i] || (written[i] && now_ms - written_ms[i] < GAP_MS)) continue;
        add(i ? Event::SETTINGS_CHANGED : Event::ACCESS_REFUSED, waiting[i]);
        waiting[i] = 0;
        written[i] = true;
        written_ms[i] = now_ms;
    }
}

size_t text(char *out, size_t cap) {
    std::unique_ptr<Stored> log(new (std::nothrow) Stored());
    if (!log || !cap) return 0;
    load(*log);
    int n = snprintf(out, cap, "brain_zero security log: the newest %u events, newest first\n", CAPACITY);
    size_t at = n > 0 ? size_t(n) : 0;
    for (unsigned i = 0; i < CAPACITY && i < log->total && at < cap; ++i) {
        const Entry &e = log->entries[(log->total - 1 - i) % CAPACITY];
        if (e.event >= unsigned(Event::COUNT)) continue;
        char when[40];
        if (e.utc) {
            const time_t t = e.utc;
            const struct tm *utc = gmtime(&t);
            if (!utc || !strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", utc)) when[0] = 0;
        } else {
            snprintf(when, sizeof when, "clock not set");
        }
        n = snprintf(out + at, cap - at, "#%lu  %s  uptime %lu s  %s", static_cast<unsigned long>(e.number), when,
                     static_cast<unsigned long>(e.uptime), NAMES[e.event]);
        if (n < 0) break;
        at += size_t(n);
        if (at >= cap) break;
        n = e.count > 1 ? snprintf(out + at, cap - at, " (%u times)\n", unsigned(e.count)) : snprintf(out + at, cap - at, "\n");
        if (n < 0) break;
        at += size_t(n);
    }
    if (at >= cap) at = cap - 1;
    out[at] = 0;
    return at;
}
}
