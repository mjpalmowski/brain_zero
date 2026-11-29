// Cached diagnostics only. No transport, settings access or control methods.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "charger_settings.h"
#include "fault_report.h"
#include "external_battery.h"

namespace diagnostics {
#if defined(BRAIN_ZERO_MP2_BENCH)
#define BRAIN_ZERO_VARIANT "-mp2-bench"
#elif defined(BRAIN_ZERO_BLE)
#define BRAIN_ZERO_VARIANT "-ble"  // not for sale; tools/publish_firmware.py refuses it
#else
#define BRAIN_ZERO_VARIANT ""
#endif
constexpr const char *BUILD = "console-preview-20261128.19" BRAIN_ZERO_VARIANT;
constexpr uint32_t RELEASE_VERSION = 2026112807;
struct Cache {
    int64_t now = 0, policy_at = -1;
    charger::View charger;
    faults::Report faults;
    int led_code = -1;
    external_battery::View external_battery;
    bool own_soc_valid = false;
    float own_soc = 0;
    bool sync_verified = false;
    float sync_target = 0, sync_age_s = -1;
    uint32_t sync_sent = 0;
    int max_charge_w = -1, max_discharge_w = -1, max_import_w = -1, max_feed_in_w = -1;
    int safety_max_w = 0;
    float minimum_soc = 0;
    uint32_t frame_errors = 0, parity_errors = 0, fifo_overflows = 0, buffer_full = 0, oversize = 0;
};
size_t to_json(const Cache &v, char *out, size_t cap);
const char *reset_name(int reason);
}
