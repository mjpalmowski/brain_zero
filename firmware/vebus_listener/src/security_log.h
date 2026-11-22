// The persistent security log of EN 18031-2 LGM-1 to LGM-4: the newest 48 events, each with a
// sequence number, the uptime and, once the clock is set, UTC. It never holds secrets or addresses.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace security_log {
constexpr unsigned CAPACITY = 48;
enum class Event : uint8_t {
    NONE, PASSWORD_SET, PASSWORD_CHANGED, PASSWORD_RESET, SIGNED_IN, SIGN_IN_FAILED, SIGNED_OUT, TOKEN_CREATED,
    ACCESS_REFUSED, WIFI_CHANGED, MQTT_CHANGED, SETTINGS_CHANGED, UPDATE_STARTED, UPDATE_KEPT, SETTINGS_FILE,
    COUNT
};
void begin();
void add(Event event, uint16_t count = 1);  // stored at once
void soon(Event event);                     // for what can repeat quickly: stored at most once a minute
void poll(uint32_t now_ms);
size_t text(char *out, size_t cap);         // newest first
}
