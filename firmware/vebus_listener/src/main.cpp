// VE.Bus listener for the ESP32-S3. An RS-485 transceiver on UART1 (RX = GPIO18, 250,000 baud 8N1)
// hears the bus. A bench build with -DVEBUS_FRAME_LOG also writes every frame to UART0 (the board's COM
// socket, 921,600 baud 8N1) as one text line; a product build must not, as that write can wait:
//   <t_us> <hex bytes>
// t_us is the estimated start of the frame's first byte, in microseconds since boot. Frames end at
// 0xFF, which never occurs inside a frame because 0xFA..0xFF are escaped. Lines starting with '#'
// carry status; they are also copied to the native USB port, whose serial output proved unreliable
// for the frames.
// It is also a bus master of its own (requester.h). Whenever no other master (an MK3) has been heard
// for 10 s it polls the Multi as Venus does, so the dashboard keeps its values. With "Run ESS from
// this ESP32" set on the ESS settings page (web.h), it runs ESS as Venus would: twice a second the
// ESS settings (ess_policy.h), kept in flash, turn the time (NTP), the SOC and the Multi's AC-out
// power into the setpoint, written every 2.5 s, and the flag word. Lines on UART0:
//   ctl arm <watts>          run ESS from here with the grid setpoint at <watts>, + = export
//   ctl disarm               stop running ESS from here
//   ctl on | ctl off         polling on (the default at boot) or off
// and test runs, during which the controller waits:
//   tx <seconds>             read requests on the live bus, at most one a second, for up to 600 s
//   bench <seconds>          the same without a Multi, to test the transceiver off the bus
//   ess <watts> <seconds>    timed setpoint writes, -100..+100 W, only with no other master
//   tx off                   (or ess off) stop a test run
// They leave on UART1's TX (GPIO17), and the transceiver's driver is switched on through its DE pin
// (GPIO16) for exactly the length of the frame, once the bus has been quiet for QUIET_US, timed to end
// just before the cycle's request cutoff. With a receive-only board, which has nothing on GPIO16 and
// GPIO17, it cannot drive the bus.
// The frames are also decoded (vebus_state.h) and, with a Wi-Fi password in wifi_secrets.h, shown
// on a dashboard at http://brain-zero.local/ (web.h) and, with a broker set on its MQTT page,
// published to Home Assistant over MQTT (mqtt_link.h).
// Build with -DVEBUS_INVERT_RX=1 if A and B are swapped (every byte then shows a framing error); TX
// is inverted with it.
#include <Arduino.h>
#include <Preferences.h>
#include <soc/esp32s3/rtc.h>
#include <esp_ota_ops.h>
#ifdef BRAIN_ZERO_BLE
#include <WiFi.h>
#include <esp_system.h>
#endif
#include <atomic>
#include <math.h>
#include <memory>
#include <new>
#include <time.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_rom_sys.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/stream_buffer.h"
#include "controller_time.h"
#include "diagnostics.h"
#include "restart_trigger.h"
#ifdef BRAIN_ZERO_INSTALLER
bool listener_restart(restart_trigger::Cause cause,char *why,size_t cap);
#endif
#include "bus_recorder.h"
#ifdef BRAIN_ZERO_BLE
#include "debug_log.h"
#endif
#include "ess_policy.h"
#include "grid_support_peak.h"
#include "ess_ac_budget.h"
#include "ess_lease.h"
#include "external_battery.h"
#ifdef BRAIN_ZERO_BLE
#include "battery_settings.h"
#endif
#include "firmware_ota.h"
#ifdef BRAIN_ZERO_BLE
#include "firmware_release_job.h"
#include "firmware_maintenance.h"
#endif
#include "ha_mqtt.h"
#include "hal/uart_ll.h"
#include "mqtt_link.h"
#include "multiplus_ii.h"
#include "requester.h"
#ifdef BRAIN_ZERO_BLE
#include "restart_bluetooth.h"
#endif
#include "rvsc.h"
#include "soc/gpio_struct.h"
#include "soc_confirm.h"
#include "upload.h"
#include "vebus_state.h"
#include "warning_history.h"
#include "factory_data.h"
#include "web.h"
#include "installer_ble.h"
#include "wifi_recovery.h"

#ifndef VEBUS_INVERT_RX
#define VEBUS_INVERT_RX 0
#endif
#ifndef VEBUS_CONTROL_AT_BOOT  // 0 keeps the controller off until "ctl on"
#define VEBUS_CONTROL_AT_BOOT 1
#endif

void listener_ess(web::EssView &v);

namespace {

constexpr uart_port_t BUS = UART_NUM_1;
constexpr int RX_PIN = 18;                 // from the transceiver's RO
constexpr int TX_PIN = 17;                 // to its DI
constexpr int DE_PIN = 16;                 // to its DE, with 10 kΩ to GND so the driver stays off while the S3 resets
constexpr int BAUD = 250000;               // measured on the bus; the community code's 256,000 is 2.4% off
constexpr int64_t BYTE_US = 40;            // start + 8 data + stop bits at 250,000 baud
constexpr int64_t QUIET_US = 200;          // before sending; the MK3 waits 67-90 µs, so it wins any tie
constexpr int RX_TIMEOUT_BYTES = 2;        // idle time, in byte times, that ends a received chunk
constexpr size_t MAX_FRAME = 300;          // longer than any frame seen; without an 0xFF, start over
constexpr int64_t STATS_US = 10000000;
constexpr unsigned long OUT_BAUD = 921600; // UART0 output
constexpr size_t BUS_TEXT_BYTES = 4096;    // the bus task's text, waiting for the loop task to write it
constexpr int64_t POLICY_US = 500000;      // the ESS settings decide twice a second
constexpr int64_t SOC_FRESH_US = 60000000, POWER_FRESH_US = 5000000, SETPOINT_FRESH_US = 13000000;
constexpr time_t CLOCK_SET_AFTER = 1767225600;  // 2026-01-01: before this, NTP hasn't set the clock
constexpr uint32_t MEMORY_SAVE_MS = 60000;      // BatteryLife's memory goes to flash at most this often
constexpr uint32_t ESS_SAVE_MS = 60000;         // and so do settings changed by Home Assistant
constexpr size_t ESS_SETTINGS_BYTES = offsetof(ess::Settings, voltage_hold_cv);
static_assert(ESS_SETTINGS_BYTES == 164, "Preserve the v1 ESS settings blob for firmware rollback");
constexpr uint32_t VOLTAGE_HOLD_LATCHED = 1u << 16;

QueueHandle_t events;
vebus::Decoder decoder;
vebus::Requester requester;
acinput::Runtime ac_input;
pvdisable::Runtime pv_disable;
std::unique_ptr<upload::Uploader> uploader;  // allocated only while a VEConfigure file is loaded
SemaphoreHandle_t state_lock;  // decoder, requester, uploader and ESS policy: run by the bus task, read by the web server
constexpr int64_t READ_FRESH_US = 300000000;  // a file is shown against a read at most 5 minutes old

ess::Settings ess_settings;  // as saved in flash; changed by the page or UART0 (listener_ess_set)
// Owned by the Arduino loop. The VE.Bus task publishes the readback under state_lock.
struct CtSave {
    ess::Settings requested;
    charger::GridCtResult bus;
    uint32_t id;
    int64_t start_deadline, retry_at;
    bool pending, saved, save_now, legacy_zone;
};
std::unique_ptr<CtSave> ct_save;
ess_lease::Lease transient_charge;
external_battery::Feed battery_input;
#ifdef BRAIN_ZERO_BLE
BatterySettings battery_settings;
battery_control::Inputs bms_inputs;
battery_control::Guard bms_guard;
battery_control::View bms_guard_view;
#endif
constexpr char TIME_ZONE_KEY[] = "time-zone";
const controller_time::Zone *time_zone = nullptr;
bool manual_time_zone = false;
ess::Policy policy;
ess::GridSupportPeak grid_peak;
ess::LowHeat saved_low_heat = ess::LowHeat::NORMAL;
ess::SocConfirm soc_confirm;
ess::Inputs ess_inputs;      // the policy's latest inputs and decision, for the page
ess::Decision decision;
int64_t policy_sample_at = -1;  // diagnostics: time of the cached policy decision
bool decide_now = false;     // settings changed: decide again at once
bool memory_dirty = false;   // BatteryLife's memory changed and waits to be saved
std::atomic<bool> voltage_hold_dirty{false};
Preferences prefs;           // flash; used from the Arduino loop task only
warnings::History warning_history; // sampled and served only by the Arduino loop task
warnings::Live warning_live;
warnings::InputWatch input_watch;
constexpr char WARNING_HISTORY_KEY[] = "warnhist1";
uint32_t system_boot_id = 0;
extern "C" volatile restart_trigger::Record brain_zero_restart_record;
using restart_trigger::Cause;
Cause pending_trigger = Cause::NONE, last_trigger = Cause::NONE;
int64_t system_restart_at = -1;
bool system_restart_wifi = false;
bool system_restart_firmware = false;
#ifdef BRAIN_ZERO_BLE
bool system_restart_maintenance = false;
#endif
bool system_restart_shutdown = false;
#ifdef BRAIN_ZERO_BLE
restart_bluetooth::Guard restart_bluetooth_guard;
#endif
const char *system_restart_message = "Ready";
// Protected by state_lock, including its bus-task read. This reservation only
// defers the automatic read-only charger refresh during release downloads.
bool firmware_download_reserved = false;
// The RTC clock keeps the original deadline over a BLE update-preparation restart.
// Clear it on other boots and when leaving Monitor only.
RTC_NOINIT_ATTR static uint64_t update_mode_until;
static constexpr uint64_t UPDATE_MODE_US = 10ULL * 60 * 1000000;
static unsigned update_mode_seconds() {
    const uint64_t clock = esp_rtc_get_time_us();
    if (clock >= update_mode_until || update_mode_until - clock > UPDATE_MODE_US) return 0;
    return (update_mode_until - clock + 999999) / 1000000;
}
ha::Settings mqtt_settings;  // as saved in flash; changed on the MQTT page (listener_mqtt_set)
bool ess_dirty = false;      // ESS settings changed by Home Assistant and not yet saved
uint32_t ess_saved_ms = 0;

struct Command {
    enum Kind : uint8_t { TEST, CONTROL_ON, CONTROL_OFF, METER_PROBE } kind;
    vebus::Requester::Mode mode;  // TEST
    int32_t seconds;              // TEST; 0 = off
    int16_t watts;                // TEST in ESS mode
};
QueueHandle_t commands;  // from the Arduino loop, which reads UART0, to the bus task

struct {
    uint32_t frames, bytes, oversize, frame_err, parity_err, fifo_ovf, buf_full, breaks, rx_lost, log_dropped;
} stats;

bus_recorder::Session recording;
uint8_t frame[MAX_FRAME];
size_t frame_len = 0;
int64_t frame_t0 = 0;
#ifdef VEBUS_STALL_TEST  // bench build only, for the watchdog test: never in a product
std::atomic<bool> stall_test{false};
#endif
bool rx_resync = false;  // bytes were lost: what follows is a fragment up to the next 0xFF
#ifdef VEBUS_FRAME_LOG
char line[24 + 3 * MAX_FRAME];
#endif
char report[1024];
TaskHandle_t bus_task_handle = nullptr;
StreamBufferHandle_t bus_text = nullptr;  // written by the bus task only, read by the loop task only

// Status lines go to UART0 and are copied to the native USB port. Those writes wait while the port's
// buffer is full, so the bus task never makes them: it leaves whole lines for the loop task, or drops them.
void write_both(const char *text, size_t n) {
    if (xTaskGetCurrentTaskHandle() == bus_task_handle) {
        if (!bus_text || xStreamBufferSpacesAvailable(bus_text) < n || xStreamBufferSend(bus_text, text, n, 0) != n) {
            stats.log_dropped++;
        }
        return;
    }
#ifdef BRAIN_ZERO_BLE
    debug_log::write(debug_log::Target::BOTH, text, n);
#else
    Serial.write(reinterpret_cast<const uint8_t *>(text), n);
    Serial0.write(reinterpret_cast<const uint8_t *>(text), n);
#endif
}

void write_bus_text() {  // loop task
    if (!bus_text) return;
    char text[256];
    for (size_t done = 0; done < BUS_TEXT_BYTES;) {
        const size_t n = xStreamBufferReceive(bus_text, text, sizeof text, 0);
        if (!n) break;
        write_both(text, n);
        done += n;
    }
}

void say(const char *fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    if (n <= 0) return;
    if (n >= (int)sizeof text) {
        n = sizeof text - 1;
        text[n - 1] = '\n';
    }
    write_both(text, n);
}

// The requester's lines about its requests; call with state_lock held, print after releasing it.
bool take_report() { return requester.take_report(report, sizeof report); }

void emit() {
#ifdef VEBUS_FRAME_LOG
    uint8_t payload[3];  // inspect only the command prefix; never copy credentials into the log buffer
    size_t pn = vebus::payload_of(frame, frame_len, payload, sizeof payload);
    bool access = pn >= 3 && payload[0] == 0x00 && payload[2] == 0x3A;
    int n;
    if (access) {
        n = snprintf(line, sizeof line, "# bus %lld access credential [redacted]\n", (long long)frame_t0);
        vebus::erase_secret(payload, sizeof payload);
    } else {
        n = snprintf(line, sizeof line, "%lld", (long long)frame_t0);
        for (size_t i = 0; i < frame_len; i++) n += snprintf(line + n, sizeof line - n, " %02X", frame[i]);
        line[n++] = '\n';
    }
#ifdef BRAIN_ZERO_BLE
    debug_log::write(debug_log::Target::UART_DEBUG, line, n);
#else
    Serial0.write(reinterpret_cast<const uint8_t *>(line), n);
#endif
#endif
    stats.frames++;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool counted = false;
    recording.observe(frame, frame_len, frame_t0);
    bool own = requester.heard(frame, frame_len, frame_t0, &counted);
    if (decoder.set_ess_register(requester.ess_setpoint_ram())) decide_now = true;
    if (counted) {  // our last frame went by unheard, and this one shows it was taken: decode it too
        size_t n_sent = 0;
        int64_t t_sent = 0;
        const uint8_t *sent = requester.sent_frame(&n_sent, &t_sent);
        decoder.feed(sent, n_sent, t_sent, true);
    }
    decoder.feed(frame, frame_len, frame_t0, own);
    requester.observe(decoder.state(), frame_t0);
    bool any = take_report();
    xSemaphoreGive(state_lock);
    if (any) write_both(report, strlen(report));
}

// Add n received bytes, the last of which finished at t_end; earlier ones are taken as back to back.
void take(const uint8_t *buf, int n, int64_t t_end) {
    for (int i = 0; i < n; i++) {
        if (rx_resync) {
            rx_resync = buf[i] != 0xFF;
            continue;
        }
        if (frame_len == MAX_FRAME) {
            stats.oversize++;
            frame_len = 0;
        }
        if (frame_len == 0) frame_t0 = t_end - (int64_t)(n - i) * BYTE_US;
        frame[frame_len++] = buf[i];
        if (buf[i] == 0xFF) {
            emit();
            frame_len = 0;
        }
    }
    stats.bytes += n;
}

// The queue first: cleared after the flush, it could lose the event of bytes that arrived in between,
// and they would then stay in the buffer.
void restart_rx() {
    xQueueReset(events);
    uart_flush_input(BUS);
    frame_len = 0;
    rx_resync = true;
    stats.rx_lost++;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    requester.receive_lost();
    xSemaphoreGive(state_lock);
}

// The driver's interrupt, on this core, buffers bytes and then queues their event, which it silently
// drops when the queue is full. Bytes buffered with no event waiting would never be read.
bool rx_stranded() {
    size_t buffered = 0;
    uart_get_buffered_data_len(BUS, &buffered);
    return buffered && !uxQueueMessagesWaiting(events);
}

// ---------------------------------------------------------------- sending

portMUX_TYPE tx_lock = portMUX_INITIALIZER_UNLOCKED;
enum Attempt { SENT, BUSY, LATE };

// Nothing on the line, and nothing half received.
IRAM_ATTR bool bus_quiet() {
    bool idle_level = !VEBUS_INVERT_RX;
    return (bool)((GPIO.in >> RX_PIN) & 1) == idle_level && UART1.fsm_status.st_urx_out == 0 &&
           UART1.status.rxfifo_cnt == 0;
}

// Put n bytes in UART1's FIFO and wait for the stop bit of the last one.
IRAM_ATTR void send_bytes(const uint8_t *b, size_t n) {
    uart_ll_write_txfifo(&UART1, b, n);
    int64_t busy_until = esp_timer_get_time() + (int64_t)n * BYTE_US - 2;  // it can't be done before this
    while (esp_timer_get_time() < busy_until) {
    }
    int64_t limit = busy_until + 100;
    while (!uart_ll_is_tx_idle(&UART1)) {
        if (esp_timer_get_time() > limit) {  // never seen; the driver goes off regardless
            uart_ll_txfifo_rst(&UART1);
            break;
        }
    }
}

// Wait until QUIET_US before the frame is due to start, watching the bus; then, once it has been quiet
// for QUIET_US, send the frame with the driver on for exactly its length. Gives up as soon as anyone
// else transmits; the caller reads their frame and decides again. Interrupts on this core stay off
// for the last look at the bus and the frame (at most about 0.75 ms), so the bus is watched without a
// break and no bytes reach the UART driver's buffer unread: the frame number stays the latest.
__attribute__((noinline)) IRAM_ATTR Attempt transmit(const uint8_t *f, size_t n, int64_t earliest_start,
                                                     int64_t latest_start, int64_t &t_start, int64_t &t_end) {
    while (esp_timer_get_time() < earliest_start - QUIET_US) {
        size_t waiting = 0;
        uart_get_buffered_data_len(BUS, &waiting);
        if (!bus_quiet() || waiting) return BUSY;
    }
    portENTER_CRITICAL(&tx_lock);
    int64_t quiet_from = esp_timer_get_time();
    size_t unread = 0;
    uart_get_buffered_data_len(BUS, &unread);  // handed over by the interrupt since the caller looked
    Attempt why = quiet_from + QUIET_US > latest_start ? LATE : unread ? BUSY : SENT;
    while (why == SENT && esp_timer_get_time() - quiet_from < QUIET_US) {
        if (!bus_quiet()) why = BUSY;
    }
    if (why != SENT) {
        portEXIT_CRITICAL(&tx_lock);
        return why;
    }
    GPIO.out_w1ts = 1u << DE_PIN;  // driver on, holding the idle 1
    esp_rom_delay_us(2);
    t_start = esp_timer_get_time();
    send_bytes(f, 2);  // the address,
    // the 2-bit pause Victron's senders leave (restarting the UART adds about 1 µs: 8 µs here measured
    // 2.24 bits on 2026-10-26),
    esp_rom_delay_us(vebus::Requester::ADDRESS_PAUSE_US - 1);
    send_bytes(f + 2, n - 2);  // and the rest
    GPIO.out_w1tc = 1u << DE_PIN;  // driver off straight after the stop bit of the 0xFF
    t_end = esp_timer_get_time();
    portEXIT_CRITICAL(&tx_lock);
    return SENT;
}

// Called whenever the bus task has caught up with everything received.
void try_request() {
    if (frame_len != 0) return;  // a frame is still coming in
    size_t buffered = 0;
    uart_get_buffered_data_len(BUS, &buffered);
    if (buffered) return;
    static uint8_t f[48];  // a 15-byte payload (a record chunk), escaped at worst
    size_t n = 0;
    int64_t earliest = 0, latest = 0;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool due = requester.due(esp_timer_get_time(), f, sizeof f, &n, &earliest, &latest);
    if (!due) {
        xSemaphoreGive(state_lock);
        return;
    }
    // Serialize the prepared frame and its physical transmission with access changes.
    int64_t t_start = 0, t_end = 0;
    Attempt result = transmit(f, n, earliest, latest, t_start, t_end);
    if (result == SENT) {
        requester.sent(f, n, t_start, t_end);
    } else {
        requester.gave_up(result == LATE);
    }
    xSemaphoreGive(state_lock);
}

// ---------------------------------------------------------------- ESS from the settings

bool fresh(const vebus::Reading &r, int64_t now, int64_t max_age) { return r.t != vebus::NEVER && now - r.t < max_age; }

// Called with state_lock held. Only later inverter readback can verify a SOC
// broadcast; the outgoing broadcast itself is not measured inverter feedback.
external_battery::View battery_view(int64_t now) {
    auto out = battery_input.view(now);
    const auto &sync = requester.soc_sync(); const auto &soc = decoder.state().soc;
    out.sync_target = sync.target_soc; out.sync_sent = sync.soc_sent; out.sync_current_sent = sync.current_sent;
    out.sync_age_s = sync.last_soc<0 || now<sync.last_soc ? -1 : float(now-sync.last_soc)/1e6f;
    out.sync_verified = out.soc_valid && sync.last_soc>=0 && out.sync_age_s>=0 && out.sync_age_s<15 &&
        soc.t>sync.last_soc && now>=soc.t && fresh(soc,now,15000000) && fabsf(soc.v-sync.target_soc)<=0.5f;
    return out;
}

#ifdef BRAIN_ZERO_BLE
// Selected BLE measurements are separate from the MQTT external-charger feed.
// This reads only the small cache copied by the Arduino loop, never BLE locks
// from the VE.Bus task. Defaults leave the existing controller policy unchanged.
external_battery::View policy_battery_view(int64_t now) {
    auto out=battery_view(now);
    if(battery_settings.control.soc_source==battery_control::SocSource::EXISTING)return out;
    float soc=0,voltage=0;
    out.enabled=true;
    out.soc_valid=battery_control::selected_soc(battery_settings.control,bms_inputs,now,soc);
    out.voltage_valid=battery_control::selected_voltage(battery_settings.control,bms_inputs,now,voltage);
    out.connected=out.soc_valid;
    out.soc=soc;out.voltage=voltage;
    const unsigned i=unsigned(battery_settings.control.soc_source)-1;
    out.soc_age_s=out.soc_valid?float(now-bms_inputs.soc_at[i])/1e6f:-1;
    out.sync_verified=out.soc_valid && fabsf(soc-out.sync_target)<=0.5f && out.sync_age_s>=0 && out.sync_age_s<15 &&
        decoder.state().soc.t>requester.soc_sync().last_soc &&
        fresh(decoder.state().soc,now,15000000) && fabsf(decoder.state().soc.v-out.sync_target)<=0.5f;
    return out;
}

// Unwind the snapshot frame before web/MQTT handlers use the Arduino task stack.
__attribute__((noinline)) void sample_bms_cache() {
    const int64_t now=esp_timer_get_time();
    battery_ble::View view;battery_ble::view(view,now);
    if(battery_settings.ble.jk_capacity_ah>0) {view.jk.capacity_ah=battery_settings.ble.jk_capacity_ah;view.jk.valid|=battery_bms::CAPACITY;}
    const auto bank=battery_bms::aggregate(view.jk,view.pace,battery_settings.ble.pace_capacity_ah);
    const auto input=battery_control::inputs(view.jk,view.pace,bank,now);
    xSemaphoreTake(state_lock,portMAX_DELAY);bms_inputs=input;xSemaphoreGive(state_lock);
}

#endif
// Caller holds state_lock. Read the same battery sample for admission and
// advertised charge power, with no extra VE.Bus requests.
ess::ModelLimits detected_limits(const vebus::State &st, int64_t now) {
    const auto *model = st.electrical_model(now);
    auto limits = ess::model_limits(model, st.reported_input_da(now), st.inverter_firmware);
    if (limits.charge_w >= 0) {
        const bool recent = st.bat_v.t >= requester.controls_invalidated_at() &&
            st.bat_v.t <= now && fresh(st.bat_v,now,POWER_FRESH_US) && isfinite(st.bat_v.v) &&
            st.bat_v.v >= model->dc_min_cv/100.f && st.bat_v.v <= model->dc_max_cv/100.f;
        if (!recent) limits.charge_w = -1;
        else {
            const int cv = int(lroundf(st.bat_v.v * 100));
            limits.charge_w = limits.charge_at_cv(*model, cv);
            const int reported_a = requester.reported_charge_max_a(now);
            if (reported_a >= 0 && reported_a * cv / 100 < limits.charge_w)
                limits.charge_w = reported_a * cv / 100;
        }
    }
    return limits;
}

// With state_lock held: decide from the decoded state, hand the result to the requester, and put a
// line in `line` when what is decided changes in kind (running, state, schedule, flag word).
bool run_policy(int64_t now, char *line, size_t cap) {
    policy_sample_at = now;
    const vebus::State &st = decoder.state();
    const int64_t control_epoch = requester.controls_invalidated_at();
    const bool firmware_ready = !requester.firmware_gate(now);
    const bool ess_candidate = !requester.ess_firmware_gate(now);
    const auto *model = st.electrical_model(now);
    const auto limits = detected_limits(st, now);
    const bool identified = model && st.inverter_firmware == requester.inverter_firmware();
    const bool hold_voltage_ok = ess::thresholds_match(ess_settings, limits);
    ess::Inputs in;
    in.now = now;
    time_t t = time(nullptr);
    in.clock_valid = t > CLOCK_SET_AFTER;
    in.utc = t;
    if (in.clock_valid && !(time_zone && controller_time::local(*time_zone, t, in.local))) {
        localtime_r(&t, &in.local);
    }
    // Not restarted when controls are invalidated, or a transfer to Ignore AC would lose its SOC.
    if (st.soc.t != vebus::NEVER) soc_confirm.sample(st.soc.v, st.soc.t);
    in.soc_valid = st.soc.t >= control_epoch && fresh(st.soc, now, SOC_FRESH_US);
    in.soc = soc_confirm.value();
    in.soc_settled = soc_confirm.settled();
#ifdef BRAIN_ZERO_BLE
    const auto battery = policy_battery_view(now);
    if(battery_settings.control.soc_source!=battery_control::SocSource::EXISTING)in.soc_valid=battery.soc_valid;
#else
    const auto battery = battery_input.view(now);
#endif
    if (battery.soc_valid) { in.soc_valid = in.soc_settled = true; in.soc = battery.soc; }
    if (battery.enabled || battery_input.synchronization_started()) {
        requester.external_battery(battery.soc_valid, battery.soc,
                                   battery.current_valid ? battery.external_current_a : 0);
    }
    in.power_valid = st.acout_w.t >= control_epoch && fresh(st.acout_w, now, POWER_FRESH_US);
    in.acout_w = st.acout_w.v;
    // The MP2 itself regulates the wired CT. The grid target stays in grid watts.
    // Converter limits need total site demand, including circuits outside AC-out.
    const auto &monitor = st.ac_monitor;
    const auto &ct_phase = monitor.phases[0];
    const auto &grid = st.acin_w;
    const int ct_setting = requester.grid_ct_setting(ess_settings.grid_ct && ess_settings.enabled, now);
    const bool ct_valid = ct_setting == 1 && monitor.phase_count == 1 && monitor.input_count == 1 && monitor.last_input == 1 &&
        monitor.input_t >= control_epoch && monitor.input_t >= 0 && monitor.input_t <= now && now - monitor.input_t < POWER_FRESH_US &&
        ct_phase.device_state >= 7 && ct_phase.device_state <= 9 && ct_phase.t >= control_epoch &&
        ct_phase.t >= 0 && ct_phase.t <= now && now - ct_phase.t < POWER_FRESH_US &&
        grid.t >= control_epoch && grid.t <= now && fresh(grid, now, POWER_FRESH_US) &&
        st.inverter_w.t == grid.t && isfinite(grid.v) && isfinite(st.inverter_w.v);
    const float ct_site_demand_w = ct_valid ? -grid.v - st.inverter_w.v : NAN;
    if (ess_settings.converter_cap) {
        const bool grid_accepted = !ac_input.requested && ac_input.grid == 1 &&
                                   requester.ac_input_wire().actual(now) == 0;
        const auto budget = ess::ac_budget(st, now, control_epoch, grid_accepted, ess_settings.charge_input_da);
        in.ac_budget_w = budget.feeder_w;
        in.charging_import_w = budget.charging_import_w;
        auto recent = [&](const vebus::Reading &r) {
            return r.t >= control_epoch && r.t <= now && fresh(r, now, 2000000);
        };
        if (recent(st.inverter_w) && recent(st.bat_v) && recent(st.bat_a) &&
            st.inverter_w.v > 0 && st.bat_v.v > 0 && st.bat_a.v > 0) {
            // Use this Multi's DC current, excluding the external rectifiers.
            // Bound transient disagreement between AC and DC sample times.
            float loss = st.inverter_w.v - st.bat_v.v * st.bat_a.v;
            in.charge_loss_w = int(fmaxf(0, fminf(loss, 0.1f * st.inverter_w.v)));
        }
    }
    if (st.bat_v.t >= control_epoch && st.bat_v.t <= now && fresh(st.bat_v, now, POWER_FRESH_US) &&
        isfinite(st.bat_v.v) && st.bat_v.v > 0 && model && st.bat_v.v <= model->dc_max_cv / 100.f) {
        in.bat_v = st.bat_v.v;
        in.voltage_at = st.bat_v.t;
    }
    // Prefer our last write, then the latest observed command or a bounded RAM readback.
    int last = requester.last_written();
    if (last == vebus::Requester::NOT_WRITTEN) {
        const auto &readback = st.setpoint_readback_w;
        const auto &setpoint = readback.t > st.setpoint_w.t &&
            readback.v <= vebus::Requester::MAX_CTL_WATTS &&
            readback.v >= -(ess_settings.converter_cap && in.ac_budget_w >= 0
                             ? in.ac_budget_w : vebus::Requester::MAX_CTL_WATTS)
            ? readback : st.setpoint_w;
        last = setpoint.t >= control_epoch && fresh(setpoint, now, SETPOINT_FRESH_US) ? (int)lroundf(setpoint.v) : 0;
    }
    ess::Settings effective = transient_charge.effective(ess_settings, now);
    if (!requester.runtime_allowed()) effective.enabled = false;
#ifdef BRAIN_ZERO_BLE
    bms_guard_view=bms_guard.update(battery_settings.control,bms_inputs,now);
    in.charge_guard_w=bms_guard_view.limited?bms_guard_view.charge_cap_w:-1;
#endif
    // Reapply ceilings to persisted settings and temporary requests after a
    // hardware swap. Never rewrite the owner's saved values on detection.
    auto cap_power = [](int requested, int maximum) {
        return requested < 0 || requested > maximum ? maximum : requested;
    };
    int discharge_ceiling = grid_peak.ceiling(limits, effective.max_discharge_w,
        identified && ess_candidate && hold_voltage_ok && effective.enabled && in.ac_budget_w >= 0 &&
        requester.control_state(now) == vebus::Requester::CtlState::WRITING,
        st, requester.fault_report(), now, control_epoch, ess_settings.max_discharge_w);
    if (in.ac_budget_w >= 0 && limits.discharge_w > limits.continuous_w &&
        grid_peak.low_heat() != ess::LowHeat::NORMAL) {
        // Including acquisition of bus control. Persist the retry before permitting discharge.
        if (grid_peak.low_heat() != ess::LowHeat::RETRY || saved_low_heat != ess::LowHeat::RETRY)
            discharge_ceiling = 0;
        else
            discharge_ceiling = cap_power(discharge_ceiling,cap_power(ess_settings.max_discharge_w,limits.continuous_w)/2);
    }
    if (identified) {
        in.model_charge_w = limits.charge_w < 0 ? 0 : limits.charge_w;
        in.model_discharge_w = discharge_ceiling;
        effective.max_discharge_w = cap_power(effective.max_discharge_w, discharge_ceiling);
        effective.max_charge_w = cap_power(effective.max_charge_w, in.model_charge_w);
    }
    // The extra import allowance is exclusively a grid-connected feature.
    // On confirmed inverter operation retain the original ESS/backup policy.
    const auto &phase = st.ac_monitor.phases[0];
    if (phase.t >= control_epoch && phase.t >= 0 && now >= phase.t && now - phase.t < 2000000 &&
        phase.device_state >= 4 && phase.device_state <= 6) {
        effective.converter_cap = false;
        effective.grid_ct = false;  // Islanded loads are supplied at AC-out.
    }
    in.charge_window = transient_charge.charge_window(ess_settings, now);
    in.grid_hold = transient_charge.active(now) && effective.max_charge_w == 0;
    ess_inputs = in;
    const bool was_latched = policy.voltage_latched();
    if (!hold_voltage_ok || !identified) {
        decision = {};
        snprintf(decision.why, sizeof decision.why, "%s", !identified ? "Waiting for verified inverter identity" : "Battery voltage thresholds are outside the detected model range");
    } else {
        decision = policy.decide(effective, in, last, ct_site_demand_w);
        if (effective.enabled && effective.grid_ct && ct_setting != 1)
            snprintf(decision.why, sizeof decision.why, "%s", ct_setting == 0
                     ? "Save the Victron CT setting in ESS to enable the inverter sensor"
                     : "Waiting for the inverter CT setting");
    }
    if (policy.voltage_latched() != was_latched) voltage_hold_dirty = true;
    acinput::Inputs ai;
    ai.now=now;
    auto cs=requester.control_state(now);
    const bool transfer_pending = requester.ignore_ac_transfer_pending(now);
    static int64_t last_control_epoch = -1;
    if (last_control_epoch != control_epoch) {
        last_control_epoch = control_epoch;
        if (ac_input.requested && !transfer_pending) ac_input.cancel("VE.Bus changed: accepting grid");
        if (pv_disable.requested) pv_disable.cancel("VE.Bus changed: restoring PV operation");
    }
    ai.owner = (firmware_ready || transfer_pending) &&
        (cs == vebus::Requester::CtlState::POLLING || cs == vebus::Requester::CtlState::CHECKING ||
         cs == vebus::Requester::CtlState::WRITING);
    ai.busy=requester.settings_busy() || requester.on();
    ai.ess_running=effective.enabled;
    ai.mode_on=ac_input.mode_on(st.actual_mode,st.actual_mode_t,now);
    ai.telemetry=st.bus_fresh(now) && fresh(st.acout_w,now,POWER_FRESH_US);
#ifdef BRAIN_ZERO_BLE
    ai.soc_valid=battery.soc_valid || (battery_settings.control.soc_source==battery_control::SocSource::EXISTING && soc_confirm.settled() && fresh(st.soc,now,15000000));
#else
    ai.soc_valid=battery.soc_valid || (soc_confirm.settled() && fresh(st.soc,now,15000000));
#endif
    // The lower of the two: reconnecting at the floor waits for nothing, leaving the grid needs both.
    ai.soc=battery.soc_valid ? battery.soc : fminf(st.soc.v,soc_confirm.value());
    ai.soc_source=battery.soc_valid ? "External battery" : "Inverter";
    ai.voltage_valid=fresh(st.bat_v,now,POWER_FRESH_US);ai.voltage=st.bat_v.v;
    ai.soc_floor=fmaxf(ess_settings.min_soc,decision.active_soc_limit);
    ai.main_state=st.device_state;ai.main_at=st.device_state_t;
    ai.overload=(in.power_valid && (!model || !model->continuous_w || fabsf(in.acout_w)>model->continuous_w)) ||
        (st.device_state_t>=0 && now-st.device_state_t<3000000 && (st.device_state<4 || st.device_state>9));
    ai.voltage_hold = decision.voltage_hold;
    ai.scheduled=decision.schedule>=0;
    ai.charging=ai.scheduled || decision.charging || transient_charge.active(now) ||
        ess_settings.mode==ess::Mode::KEEP_CHARGED || system_restart_at>=0;
    bool timed = transient_charge.active(now);
    for(const auto &slot:ess_settings.schedule)timed=timed||slot.enabled;
    ai.clock_ready=!timed || in.clock_valid;
    ac_input.update(ai,requester.ac_input_wire());
    pv_disable.update(ac_input,requester.pv_wire(),now);
    requester.pv_target(pv_disable.requested,now);
    requester.ac_input_target(ac_input.requested);
    // Stopped, the flag word goes back to normal; the requester writes it only once the check read
    // has found it, which needs ESS to have run from here since the last restart.
    const int normal = ess::FLAG_NO_DC_PV_FEED_IN;
    const bool ess_allowed = ess_candidate && identified && limits.discharge_w >= 0 && model->charger_a && hold_voltage_ok;
    const bool write = ess_allowed && (control_epoch < 0 || in.power_valid) && decision.write;
#ifdef BRAIN_ZERO_BLE
    // A stale AC-out reading suspends setpoint writes, but must not clear a
    // battery-protection NO_CHARGE flag. Disabling ESS still restores normal.
    const bool guard_stop=effective.enabled && (in.charge_guard_w>=0 || effective.grid_ct) && (decision.flags&ess::FLAG_NO_CHARGE);
    requester.target(write, decision.setpoint_w, ess_allowed ? ((write||guard_stop) ? decision.flags : normal) : -1,
                     effective.converter_cap ? in.ac_budget_w : vebus::Requester::MAX_CTL_WATTS);
#else
    requester.target(write, decision.setpoint_w, ess_allowed ? (write ? decision.flags : normal) : -1,
                     effective.converter_cap ? in.ac_budget_w : vebus::Requester::MAX_CTL_WATTS);
#endif
    if (policy.changed()) memory_dirty = true;
    static uint32_t last_kind = 0xFFFFFFFF;
    const ess::Decision &d = decision;
    uint32_t kind = (uint32_t)d.write | (uint32_t)d.state << 1 | (uint32_t)(d.schedule + 1) << 5 |
                    (uint32_t)d.charging << 8 | (uint32_t)d.flags << 9 | (uint32_t)ess_settings.mode << 13 |
                    (uint32_t)d.voltage_hold << 15;
    if (kind == last_kind) return false;
    last_kind = kind;
    snprintf(line, cap, "# ess: %s, %s, state %u (%s): setpoint %+d W (target %+d W), flag word 0x%02X: %s\n",
             d.write ? "running" : "stopped", ess::mode_name(ess_settings.mode), d.state, ess::state_name(d.state),
             d.setpoint_w, d.target_w, d.flags, d.why);
    return true;
}

void save_settings(const ess::Settings &s) { prefs.putBytes("settings", &s, ESS_SETTINGS_BYTES); }

bool save_time_zone(const controller_time::Zone *zone, bool manual) {
    char record[64];
    const int length = snprintf(record, sizeof record, "%c:%s", manual ? 'm' : 'a',
                                zone ? controller_time::name(*zone) : "");
    return length > 0 && size_t(length) < sizeof record &&
           prefs.putString(TIME_ZONE_KEY, record) == size_t(length);
}

void save_mqtt(const ha::Settings &s) { prefs.putBytes("mqtt", &s, sizeof s); }

void load_settings() {
    battery_input.enabled(prefs.getBool("extbat", false));
#ifdef BRAIN_ZERO_BLE
    BatterySettings bm;
    if(prefs.getBytesLength("bms")==sizeof bm && prefs.getBytes("bms",&bm,sizeof bm)==sizeof bm &&
       battery_ble::normalize(bm.ble) && battery_control::valid(bm.control))battery_settings=bm;
#endif
    acinput::Config ac;
    if(prefs.getBytesLength("acinput")==sizeof ac && prefs.getBytes("acinput",&ac,sizeof ac)==sizeof ac && acinput::valid(ac))ac_input.config=ac;
    pvdisable::Config pv;
    if(prefs.getBytesLength("pvdisable")==sizeof pv && prefs.getBytes("pvdisable",&pv,sizeof pv)==sizeof pv && pvdisable::valid(pv))pv_disable.config=pv;
    ess::Settings s;
    if (prefs.getBytesLength("settings") == ESS_SETTINGS_BYTES &&
        prefs.getBytes("settings", &s, ESS_SETTINGS_BYTES) == ESS_SETTINGS_BYTES &&
        s.version == ess::Settings().version && ess::validate(s, nullptr, 0)) {
        ess_settings = s;
    }
    if (prefs.isKey(TIME_ZONE_KEY)) {
        const String record = prefs.getString(TIME_ZONE_KEY);
        if (record.length() >= 2 && record[1] == ':' && (record[0] == 'a' || record[0] == 'm')) {
            time_zone = controller_time::find(record.c_str() + 2);
            manual_time_zone = record[0] == 'm' && (time_zone || record.length() == 2);
        }
    }
    const uint32_t hold = prefs.getUInt("volthold", 0);
    const uint16_t cv = uint16_t(hold);
    if (!(hold & 0xfffe0000u) && ess::valid_hold_voltage(cv)) {
        ess_settings.voltage_hold_cv = cv;
        policy.restore_voltage_hold(cv, (hold & VOLTAGE_HOLD_LATCHED) != 0);
    }
#ifdef BRAIN_ZERO_BLE
    const uint32_t release = prefs.getUInt("voltrel", 0);
    if (release <= ess::MAX_HOLD_CV && ess::valid_hold_voltage(uint16_t(release)) &&
        (!release || release > ess_settings.voltage_hold_cv)) ess_settings.voltage_release_cv = uint16_t(release);
#endif
    const int charge_input = prefs.getInt("chargeinput", -1);
    ess_settings.charge_input_da = charge_input >= -1 && charge_input <= 1000 ? charge_input : 0;
    const uint8_t saved_grid = prefs.getUChar("schedgrid", 0);
    ess_settings.grid_ct = (saved_grid & 0x20) != 0;
    ess_settings.block_grid_charge = (saved_grid & 0x40) != 0;
    ess_settings.schedule_grid_mask = saved_grid & ((1u << ess::SCHEDULES) - 1);
    ess::retire_shared_limit(ess_settings, (saved_grid & 0x80) != 0);
    ess::Memory m;
    if (prefs.getBytesLength("memory") == sizeof m && prefs.getBytes("memory", &m, sizeof m) == sizeof m &&
        m.version == ess::Memory().version) {
        policy.memory = m;
    }
    ha::Settings q;
    if (prefs.getBytesLength("mqtt") == sizeof q && prefs.getBytes("mqtt", &q, sizeof q) == sizeof q &&
        q.version == ha::Settings().version && ha::validate(q, nullptr, 0)) {
        mqtt_settings = q;
    }
}

// ---------------------------------------------------------------- the bus task

void print_stats(int64_t now) {
    char wifi[96], tx[200], ess_text[64];
    web::describe(wifi, sizeof wifi);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    requester.describe(now, tx, sizeof tx);
    snprintf(ess_text, sizeof ess_text, "ess=%s state=%u sp=%+d target=%+d flags=%u", ess_settings.enabled ? "run" : "stop",
             decision.state, decision.setpoint_w, decision.target_w, decision.flags);
    xSemaphoreGive(state_lock);
    say("# %lld frames=%lu bytes=%lu frame_err=%lu parity_err=%lu fifo_ovf=%lu buf_full=%lu breaks=%lu oversize=%lu "
        "rx_lost=%lu log_dropped=%lu %s %s %s\n",
        (long long)now, (unsigned long)stats.frames, (unsigned long)stats.bytes, (unsigned long)stats.frame_err,
        (unsigned long)stats.parity_err, (unsigned long)stats.fifo_ovf, (unsigned long)stats.buf_full,
        (unsigned long)stats.breaks, (unsigned long)stats.oversize,
        (unsigned long)stats.rx_lost, (unsigned long)stats.log_dropped, tx, ess_text, wifi);
}

void bus_task(void *) {
    static uint8_t buf[256];
    uart_event_t ev;
    int64_t next_policy = 0;
    static char ess_line[320];
    bus_task_handle = xTaskGetCurrentTaskHandle();
    // The SDK's watchdog restarts the chip after 5 s without a reset from a watched task. It watches
    // no task on this core unless one subscribes.
    const bool watched = esp_task_wdt_add(nullptr) == ESP_OK;
    if (!watched) say("# bus task: watchdog unavailable\n");
    for (;;) {
        if (watched) esp_task_wdt_reset();
#ifdef VEBUS_STALL_TEST
        while (stall_test) vTaskDelay(1000);
#endif
        if (xQueueReceive(events, &ev, pdMS_TO_TICKS(50))) {
            int64_t now = esp_timer_get_time();
            switch (ev.type) {
            case UART_DATA: {
                // A chunk that ended on the idle timeout finished RX_TIMEOUT_BYTES byte times ago;
                // one handed over because the FIFO filled finished just now.
                int64_t chunk_end = ev.timeout_flag ? now - RX_TIMEOUT_BYTES * BYTE_US : now;
                size_t left = ev.size;
                while (left > 0) {
                    int n = uart_read_bytes(BUS, buf, left < sizeof buf ? left : sizeof buf, 0);
                    if (n <= 0) break;
                    left -= n;
                    take(buf, n, chunk_end - (int64_t)left * BYTE_US);
                }
                break;
            }
            case UART_FIFO_OVF:
                stats.fifo_ovf++;
                restart_rx();
                break;
            case UART_BUFFER_FULL:
                stats.buf_full++;
                restart_rx();
                break;
            case UART_FRAME_ERR:
                stats.frame_err++;
                break;
            case UART_PARITY_ERR:
                stats.parity_err++;
                break;
            case UART_BREAK:
                stats.breaks++;
                break;
            default:
                break;
            }
        }
        int64_t now = esp_timer_get_time();
        Command c;
        xSemaphoreTake(state_lock, portMAX_DELAY);
        while (xQueueReceive(commands, &c, 0)) {
            switch (c.kind) {
            case Command::TEST: requester.start(now, c.seconds, c.mode, c.watts); break;
            case Command::CONTROL_ON: requester.control(true); break;
            case Command::CONTROL_OFF: requester.control(false); break;
            case Command::METER_PROBE:
                requester.probe_meters(now);
                break;
            }
        }
        bool ess_changed = false;
        if (now >= next_policy || decide_now) {
            decide_now = false;
            next_policy = now + POLICY_US;
            ess_changed = run_policy(now, ess_line, sizeof ess_line);
        }
        requester.tick(now);
        if (uploader) uploader->step(requester, now, (int64_t)time(nullptr));
        if (!firmware_download_reserved) requester.watch_charger(now);
        if (decoder.set_ess_register(requester.ess_setpoint_ram())) decide_now = true;
        bool any = take_report();
        xSemaphoreGive(state_lock);
        if (ess_changed) write_both(ess_line, strlen(ess_line));
        if (any) write_both(report, strlen(report));
        if (rx_stranded()) restart_rx();
        try_request();
    }
}

// Lines from the Pi on UART0. Unprintable bytes are dropped, and a line left unfinished for 200 ms is
// forgotten: junk from a glitch on the port once filled the buffer and swallowed the next command.
void read_commands() {
    static char cmd[40];
    static size_t len = 0;
    static uint32_t last_ms = 0;
    while (Serial0.available()) {
        int ch = Serial0.read();
        uint32_t now_ms = millis();
        if (now_ms - last_ms > 200) len = 0;
        last_ms = now_ms;
        if (ch != '\n' && ch != '\r') {
            if (ch >= 0x20 && ch < 0x7F && len < sizeof cmd - 1) cmd[len++] = (char)ch;
            continue;
        }
        cmd[len] = 0;
        if (len == 0) continue;
        len = 0;
        if (strcmp(cmd, "wifi reconnect") == 0) {
            web::reconnect();
            continue;
        }
#ifdef BRAIN_ZERO_INSTALLER
        if (strcmp(cmd, "installer restart") == 0) {
            char why[120]{};
            say("# installer: %s\n",listener_restart(restart_trigger::Cause::INSTALLER_UART,why,sizeof why)?"restart queued":why);
            continue;
        }
        if (strcmp(cmd, "installer status") == 0) {
            char line[160]; installer_ble::describe(line,sizeof line); say("# installer: %s\n",line);
            continue;
        }
        if (strcmp(cmd, "installer setup") == 0) {
            say("# installer: %s\n",web::installer_setup()?"setup Wi-Fi active":"setup unavailable");
            continue;
        }
#endif
        if (strcmp(cmd, "wifi reset") == 0) {
            say("# wifi: %s\n", web::reset_wifi() ? "restoring provisioned network" : "could not restore provisioned network");
            continue;
        }
        if (strcmp(cmd, "web password reset") == 0) {
            say("# web: %s\n", web::reset_password() ? "password and API token cleared; web, API and MQTT are locked; set one at /setup on the setup network" : "could not clear password");
            continue;
        }
#ifdef VEBUS_STALL_TEST
        if (strcmp(cmd, "stall bus task") == 0) {
            say("# bus task stalled: the watchdog must restart the unit within 6 seconds\n");
            stall_test = true;
            continue;
        }
#endif
        Command c = {Command::TEST, vebus::Requester::Mode::OFF, 0, 0};
        long s = 0, w = 0;
        bool arm = sscanf(cmd, "ctl arm %ld", &w) == 1;
        if (arm || strcmp(cmd, "ctl disarm") == 0) {  // the same as on the ESS settings page
            web::EssView v;
            listener_ess(v);
            v.settings.enabled = arm;
            if (arm) v.settings.grid_setpoint_w = (int)-w;
            char why[120];
            const bool saved = listener_ess_set(v.settings, why, sizeof why, true);
            if (saved) web::settings_changed();
            if (!saved) {
                say("# control: refused: %s\n", why);
            } else if (arm) {
                say("# control: ESS from here, grid setpoint %+ld W (+ = export)\n", w);
            } else {
                say("# control: ESS from here off\n");
            }
            continue;
        }
        if (strcmp(cmd, "tx off") == 0 || strcmp(cmd, "bench off") == 0 || strcmp(cmd, "ess off") == 0) {
            c.seconds = 0;
        } else if (strcmp(cmd, "meters") == 0) {
            c.kind=Command::METER_PROBE;
        } else if (strcmp(cmd, "ctl on") == 0) {
            c.kind = Command::CONTROL_ON;
        } else if (strcmp(cmd, "ctl off") == 0) {
            c.kind = Command::CONTROL_OFF;
        } else if (sscanf(cmd, "tx %ld", &s) == 1) {
            c.seconds = s;
            c.mode = vebus::Requester::Mode::READ;
        } else if (sscanf(cmd, "bench %ld", &s) == 1) {
            c.seconds = s;
            c.mode = vebus::Requester::Mode::BENCH;
        } else if (sscanf(cmd, "ess %ld %ld", &w, &s) == 2 && w >= -32768 && w <= 32767) {
            c.seconds = s;
            c.mode = vebus::Requester::Mode::ESS;
            c.watts = (int16_t)w;  // the requester refuses anything beyond +-100 W
        } else {
            say("# unknown command \"%s\": use meters, ctl arm <watts>, ctl disarm, ctl on, ctl off, tx <seconds>, "
                "bench <seconds>, ess <watts> <seconds>, tx off, wifi reconnect, wifi reset, or web password reset\n",
                cmd);
            continue;
        }
        xQueueSend(commands, &c, 0);
    }
}

}  // namespace

int bus_recorder::begin(uint32_t &id) {
    const int64_t now = esp_timer_get_time();
    if (recording.rows && now - recording.start < DURATION_US) return 409;
    Row *storage = recording.rows ? recording.rows : static_cast<Row *>(malloc(sizeof(Row) * CAPACITY));
    if (!storage) return 503;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    recording.rows = storage;
    recording.start = esp_timer_get_time();
    recording.total = 0;
    if (!++recording.id) ++recording.id;
    id = recording.id;
    xSemaphoreGive(state_lock);
    return 200;
}
bool bus_recorder::read(uint32_t id, uint32_t cursor, Page &page, Row *out) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool ok = recording.rows && id == recording.id && cursor <= recording.total;
    if (ok) page = recording.read(cursor, esp_timer_get_time(), out);
    xSemaphoreGive(state_lock);
    return ok;
}

ess::ModelLimits listener_model_limits() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto &st = decoder.state();
    const auto now = esp_timer_get_time();
    auto limits = detected_limits(st, now);
    xSemaphoreGive(state_lock);
    return limits;
}

// The ESS settings and what they make the controller do, for the pages and UART0.
const char *listener_set_inverter_access(unsigned value) {
    using Access = vebus::Requester::Access;
    if (value > static_cast<unsigned>(Access::CONTROL)) return "Unknown inverter access mode";
    const auto next = static_cast<Access>(value);
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const char *error = requester.access_change_problem(next, esp_timer_get_time());
    if (!error && next != requester.access()) {
        if ((uploader && uploader->busy()) || ac_input.requested || pv_disable.requested)
            error = "Finish the active inverter operation before changing access";
        else if (prefs.putUChar("invaccess", value) != 1)
            error = "Could not save inverter access";
        else {
            requester.set_access(next);
            update_mode_until = 0;
            transient_charge = {};
            decide_now = true;
        }
    }
    xSemaphoreGive(state_lock);
    return error;
}

bool listener_reset_low_heat() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool clear = grid_peak.can_reset_heat(esp_timer_get_time());
    if (clear && prefs.putUChar("lowheat",0) == 1) {
        grid_peak.restore_low_heat(0);
        saved_low_heat = ess::LowHeat::NORMAL;
        decide_now = true;
        xSemaphoreGive(state_lock);
        return true;
    }
    xSemaphoreGive(state_lock);
    return false;
}

void listener_ess(web::EssView &v) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    v.access = static_cast<unsigned>(requester.access());
    v.settings = ess_settings;
    if (!requester.runtime_allowed()) v.settings.enabled = false;
    v.decision = decision;
    v.memory = policy.memory;
    const int64_t now = esp_timer_get_time();
    const auto &st = decoder.state();
    v.limits = detected_limits(st, now);
    v.warning_support_w = grid_peak.warning_ceiling();
    v.low_heat = grid_peak.low_heat();
    v.heat_reset_ready = grid_peak.can_reset_heat(now);
    if (v.low_heat != ess::LowHeat::NORMAL && v.limits.discharge_w > v.limits.continuous_w)
        v.warning_support_w = v.low_heat == ess::LowHeat::RETRY ? ess_inputs.model_discharge_w : 0;
    v.ctl = requester.control_state_name(now);
    if (v.settings.enabled) {
        if (const char *reason = requester.ess_firmware_gate(now))
            snprintf(v.decision.why, sizeof v.decision.why, "%s", reason);
    }
    v.multi_flags = requester.multi_flags();
    v.inverter = requester.inverter_view(now, st);
    if (!strcmp(v.inverter.ess_layout, "absent")) {
        v.decision = {};
        snprintf(v.decision.why, sizeof v.decision.why, "ESS Assistant not installed");
    }
    v.voltage_valid = fresh(st.bat_v, now, ess::HOLD_SAMPLE_MAX_US) && isfinite(st.bat_v.v) && st.bat_v.v > 0;
    v.voltage = st.bat_v.v;
    v.voltage_hold_confirmed = v.decision.voltage_hold && ac_input.grid == 1 &&
        requester.control_state(now) == vebus::Requester::CtlState::WRITING && st.discharge_disabled(now) == 1 &&
        (int(st.flags.v) & ess::FLAG_NO_CHARGE);
    v.soc_valid = ess_inputs.soc_valid;
    v.soc = ess_inputs.soc;
#ifdef BRAIN_ZERO_BLE
    const auto battery = policy_battery_view(now);
    switch (battery_settings.control.soc_source) {
        case battery_control::SocSource::JK: v.external_soc_label = "JK"; break;
        case battery_control::SocSource::PACE: v.external_soc_label = "PACE over BLE"; break;
        case battery_control::SocSource::BANK: v.external_soc_label = "Combined bank"; break;
        default: v.external_soc_label = battery.soc_valid ? "External battery SOC" : nullptr; break;
    }
#else
    const auto battery = battery_input.view(now);
    v.external_soc_label = battery.soc_valid ? "External battery SOC" : nullptr;
#endif
    v.external_soc_value = battery.soc;
    v.external_soc_age_s = battery.soc_valid ? battery.soc_age_s : -1;
    v.clock_valid = ess_inputs.clock_valid;
    v.detect_time_zone = !time_zone && !manual_time_zone;
    v.time_zone = time_zone ? controller_time::name(*time_zone) : "";
    if (v.clock_valid) {
        strftime(v.clock, sizeof v.clock, time_zone ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H:%M:%S %Z",
                 &ess_inputs.local);
    } else {
        snprintf(v.clock, sizeof v.clock, "not set yet (NTP)");
    }
    xSemaphoreGive(state_lock);
}

// Only the Arduino loop reads or changes the stored choice. The bus task uses
// the zone under state_lock when calculating the next ESS setpoint.
const char *listener_time_zone(bool &manual) {
    manual = manual_time_zone;
    return time_zone ? controller_time::name(*time_zone) : "";
}

bool listener_time_zone_set(const controller_time::Zone *zone, bool manual, bool first_detection) {
    if (first_detection && (time_zone || manual_time_zone)) return true;
    if (!zone) zone = time_zone;  // Keep the current rule if the browser could not supply a zone.
    if (zone == time_zone && manual == manual_time_zone) return true;
    if (!save_time_zone(zone, manual)) return false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (zone != time_zone) {
        time_zone = zone;
        policy.reset_schedule_hold();
        decide_now = true;
    }
    manual_time_zone = manual;
    xSemaphoreGive(state_lock);
    return true;
}

// One-shot inverter commands from the web page or MQTT; the bus task sends and verifies them.
bool listener_inverter_command(const char *key, const char *value, char *why, size_t cap) {
    inverter::Command c;
    if (!inverter::parse(key, value, c, why, cap)) return false;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = requester.operate(esp_timer_get_time(), c, decoder.state(), why, cap);
    xSemaphoreGive(state_lock);
    return ok;
}

#ifdef BRAIN_ZERO_INSTALLER
void listener_installer_read_state(bool &active,bool &done) {
    xSemaphoreTake(state_lock,portMAX_DELAY);
    const auto &read=requester.settings();
    active=read.active;done=read.done && !read.inspection;
    xSemaphoreGive(state_lock);
}
bool listener_installer_access() { return requester.settings_allowed(); }
int listener_installer_target() { return ess_settings.max_charge_w; }
#endif

void listener_charger(charger::View &v) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto now = esp_timer_get_time();
    v = requester.charger_view(now);
    const auto &reading = decoder.state().bat_v;
    if (reading.t >= requester.controls_invalidated_at() && reading.t <= now && fresh(reading, now, POWER_FRESH_US))
        v.battery_v = reading.v;
    xSemaphoreGive(state_lock);
}

bool listener_charger_read(char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = requester.read_charger(esp_timer_get_time(), why, cap);
    xSemaphoreGive(state_lock);
    return ok;
}

// Persist the ESS ceiling before queuing the verified inverter change, so closing
// the browser cannot interrupt the save and a bus failure still leaves ESS bounded.
bool listener_charge_power(int watts, int &amps, int64_t &job, char *why, size_t cap) {
    if (ct_save && ct_save->pending) { snprintf(why, cap, "Wait for the inverter CT change to finish"); return false; }
    if (!requester.settings_allowed()) { snprintf(why, cap, "Monitor only blocks inverter settings changes"); return false; }
    charger::Change change{};
    charger::View initial;
    if (watts >= 0) {
        listener_charger(initial);
        if (!charger::power_change(initial, watts, initial.battery_v, change, why, cap)) return false;
    }
    auto settings = ess_settings;
    settings.max_charge_w = watts;
    if (prefs.putBytes("settings", &settings, ESS_SETTINGS_BYTES) != ESS_SETTINGS_BYTES) {
        snprintf(why, cap, "Charging power could not be saved");
        return false;
    }
    xSemaphoreTake(state_lock, portMAX_DELAY);
    ess_settings.max_charge_w = watts;
    decide_now = true;
    bool ok = true;
    if (watts >= 0) {
        const auto now = esp_timer_get_time();
        const auto current = requester.charger_view(now);
        ok = current.status.product_id == initial.status.product_id &&
             current.status.firmware == initial.status.firmware &&
             current.status.nominal_voltage == initial.status.nominal_voltage;
        if (ok) ok = requester.set_charger(now, change, why, cap);
        if (ok) {
            job = now;
            amps = change.raw[charger::CURRENT];
        } else {
            snprintf(why, cap, "ESS power saved. Inverter current unconfirmed. Retry when ready.");
        }
    }
    xSemaphoreGive(state_lock);
    return ok;
}

bool listener_charger_set(const charger::Change &change, char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = requester.set_charger(esp_timer_get_time(), change, why, cap);
    xSemaphoreGive(state_lock);
    return ok;
}

// Explicit PowerAssist reads share the existing serialized settings engine.
// Cached GETs do not schedule any bus traffic.
void listener_assist(charger::View &v) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    v = requester.charger_view(esp_timer_get_time(), charger::Profile::ASSIST);
    xSemaphoreGive(state_lock);
}
bool listener_assist_read(char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = requester.read_charger(esp_timer_get_time(), why, cap, charger::Profile::ASSIST);
    xSemaphoreGive(state_lock);
    return ok;
}
bool listener_assist_set(const charger::Change &change, char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = requester.set_charger(esp_timer_get_time(), change, why, cap, charger::Profile::ASSIST);
    xSemaphoreGive(state_lock);
    return ok;
}

void listener_system(uint32_t &boot_id, bool &pending, const char *&message) {
    boot_id = system_boot_id; pending = system_restart_at >= 0; message = system_restart_message;
}
size_t listener_ac_input_json(char *out,size_t cap) {
    acinput::Runtime r;acinput::Wire w;
    xSemaphoreTake(state_lock,portMAX_DELAY);r=ac_input;w=requester.ac_input_wire();r.latest.now=esp_timer_get_time();
    r.can_enable = r.can_enable && requester.runtime_allowed() && !requester.firmware_gate(r.latest.now) && w.ready(r.latest.now);
    xSemaphoreGive(state_lock);
    return acinput::to_json(r,w,out,cap);
}
size_t listener_pv_json(char *out,size_t cap){
    pvdisable::Runtime r;pvdisable::Wire w;
    xSemaphoreTake(state_lock,portMAX_DELAY);r=pv_disable;w=requester.pv_wire();r.now=esp_timer_get_time();
    r.can_enable = r.can_enable && requester.runtime_allowed() && !requester.firmware_gate(r.now) && w.ready(r.now);
    xSemaphoreGive(state_lock);
    return pvdisable::to_json(r,w,out,cap);
}
bool listener_pv_request(bool disable,uint32_t base,char *why,size_t cap){
    xSemaphoreTake(state_lock,portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    const char *blocked = !requester.runtime_allowed() ? "Requires Control my inverter" : disable ? requester.firmware_gate(now) : nullptr;
    const auto &wire = requester.pv_wire();
    if (!blocked && disable && !strcmp(requester.ess_layout_status(now), "absent"))
        blocked = "AC PV control requires the ESS Assistant";
    if (!blocked && disable && !wire.wanted && !wire.ready(now))
        blocked = "Wait for fresh PV flag readback and idle controls";
    const bool ok = !blocked && pv_disable.request(disable,base,why,cap);
    if (blocked) snprintf(why, cap, "%s", blocked);
    if(ok){requester.pv_target(pv_disable.requested,now,!disable);decide_now=true;}
    xSemaphoreGive(state_lock);return ok;
}
bool listener_pv_config(const pvdisable::Config &c,uint32_t base,char *why,size_t cap){
    if(!pvdisable::valid(c)){snprintf(why,cap,"Use a restoration duration of 10 to 300 seconds");return false;}
    xSemaphoreTake(state_lock,portMAX_DELAY);bool same=base==pv_disable.revision;xSemaphoreGive(state_lock);
    if(!same){snprintf(why,cap,"PV control changed; refresh before saving");return false;}
    if(prefs.putBytes("pvdisable",&c,sizeof c)!=sizeof c){snprintf(why,cap,"PV duration storage failed");return false;}
    xSemaphoreTake(state_lock,portMAX_DELAY);pv_disable.config=c;pv_disable.revision++;decide_now=true;xSemaphoreGive(state_lock);return true;
}
bool listener_ac_input_request(bool ignore,uint32_t base,char *why,size_t cap) {
    xSemaphoreTake(state_lock,portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    const char *blocked = !requester.runtime_allowed() ? "Requires Control my inverter" : ignore ? requester.firmware_gate(now) : nullptr;
    const auto &wire = requester.ac_input_wire();
    if (!blocked && ignore && !wire.wanted && !wire.ready(now))
        blocked = "Wait for confirmed grid connection, fresh SOC above floor + 2%, and idle controls";
    const bool changed = ignore != ac_input.requested;
    const bool ok = !blocked && ac_input.request(ignore,base,wire,why,cap);
    if (blocked) snprintf(why, cap, "%s", blocked);
    if(ok){
        if(changed){requester.ac_input_target(ac_input.requested);decide_now=true;}
        const char *message = ignore ? "Switching to battery" : "Reconnecting to grid";
        if(!changed && !ignore && ac_input.grid==1 && wire.actual(now)==0)message="Grid connected";
        if(!changed && ignore && !strcmp(ac_input.phase,"islanded"))message="Running from battery";
        snprintf(why,cap,"%s",message);
    }
    xSemaphoreGive(state_lock);return ok;
}
bool listener_ac_input_config(const acinput::Config &c,uint32_t base,char *why,size_t cap) {
    xSemaphoreTake(state_lock,portMAX_DELAY);
    const auto &wire = requester.ac_input_wire();
    const auto *model = wire.supported && !requester.firmware_gate(esp_timer_get_time()) ? multiplus_ii::find(wire.firmware) : nullptr;
    xSemaphoreGive(state_lock);
    if(!model || !acinput::valid(c,model->nominal_voltage)){snprintf(why,cap,"Invalid or unavailable reconnect protection range");return false;}
    xSemaphoreTake(state_lock,portMAX_DELAY);bool same=base==ac_input.revision;xSemaphoreGive(state_lock);
    if(!same){snprintf(why,cap,"AC-input settings changed; reload before saving");return false;}
    if(prefs.putBytes("acinput",&c,sizeof c)!=sizeof c){snprintf(why,cap,"Protection settings storage failed");return false;}
    xSemaphoreTake(state_lock,portMAX_DELAY);ac_input.config=c;ac_input.revision++;decide_now=true;xSemaphoreGive(state_lock);
    return true;
}
static bool manual_restart_busy_locked(int64_t now) {
    return requester.settings_busy() || ac_input.requested || requester.ac_input_wire().actual(now) == 1 ||
           pv_disable.requested || (requester.pv_wire().supported && requester.pv_wire().actual(now) != 0);
}

#ifdef BRAIN_ZERO_BLE
static bool restart_pause_bluetooth() {
    auto disabled = battery_settings.ble;
    disabled.enabled = false;
    return battery_ble::apply(disabled); // Runtime-only pause; saved settings are unchanged.
}
static bool restart_restore_bluetooth() {
    if (!firmware_release_job::worker_idle() || firmware_ota::uploading()) return false;
    return battery_ble::apply(battery_settings.ble);
}
static const restart_bluetooth::Hooks restart_bluetooth_hooks{
    restart_pause_bluetooth, battery_ble::quiescent, restart_restore_bluetooth};

#endif
const char *listener_last_restart_trigger() { return restart_trigger::label(last_trigger); }

void listener_cancel_manual_restart() {
    // Called synchronously by the request that reserved the restart, before the loop can service it.
    system_restart_at = -1;
    pending_trigger = Cause::NONE;
    system_restart_message = "Restart cancelled: settings storage failed";
}

bool listener_restart(Cause cause, char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool busy = manual_restart_busy_locked(esp_timer_get_time());
    xSemaphoreGive(state_lock);
    if (busy || system_restart_at >= 0) {
        snprintf(why, cap, "%s", busy ? "Reconnect AC input and wait for inverter operations to finish" : "Controller restart already pending");
        return false;
    }
#ifdef BRAIN_ZERO_BLE
    if (restart_bluetooth_guard.restoring() || !firmware_release_job::worker_idle() || firmware_ota::uploading() ||
        firmware_maintenance::state().active() || firmware_maintenance::state().pending()) {
        snprintf(why, cap, "Finish the current firmware update first."); return false;
    }
#endif
    pending_trigger = cause;
    system_restart_at = esp_timer_get_time() + 1000000; // send the HTTP response first
    system_restart_message = "Controller restart queued";
    return true;
}

static bool wifi_restart_safe_locked(int64_t now) {
    const auto &s = decoder.state();
    const auto &ac_wire = requester.ac_input_wire();
    const auto &pv_wire = requester.pv_wire();
    return !requester.settings_busy() && !requester.on() &&
           !ac_input.requested && ac_wire.actual(now) == 0 &&
           !pv_disable.requested && (!pv_wire.supported || pv_wire.actual(now) == 0) &&
           ac_input.grid == 1 && warnings::fresh(ac_input.latest.now, now, 2000000) &&
           s.bus_fresh(now) && fresh(s.mains_v, now, POWER_FRESH_US) && s.mains_v.v > 100 &&
           s.actual_mode == 7 && warnings::fresh(s.actual_mode_t, now);
}

bool listener_wifi_restart(bool has_ip) {
    if (system_restart_at >= 0) return system_restart_wifi;
    const int64_t now = esp_timer_get_time();
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool safe = wifi_restart_safe_locked(now);
    xSemaphoreGive(state_lock);
    if (!safe) return false;
    pending_trigger = has_ip ? Cause::WIFI_GATEWAY : Cause::WIFI_NO_IP;
    system_restart_wifi = true;
    system_restart_shutdown = true; // The Wi-Fi loop starts the radio shutdown immediately.
    system_restart_at = now + int64_t(wifi_recovery::RESTART_WAIT_MS) * 1000;
    system_restart_message = "Restart queued after repeated Wi-Fi failures";
    say("# wifi: queued controller restart after repeated network recovery attempts\n");
    return true;
}

static const char *update_mode_problem_locked(int64_t now) {
    if (requester.access() != vebus::Requester::Access::MONITOR) return "Select Monitor only before enabling Update mode.";
    if (requester.settings_busy() || requester.on() || ac_input.requested || pv_disable.requested)
        return "Finish the active inverter operation first.";
    const auto &s = decoder.state();
    if (s.last_multi < 0 && s.last_master < 0) return nullptr;
    if (!s.bus_fresh(now) || !warnings::fresh(s.last_master, now, 3000000) ||
        requester.control_state(now) != vebus::Requester::CtlState::PAUSED)
        return "Waiting for a GX controller on VE.Bus.";
    return nullptr;
}

unsigned listener_update_mode(const char **unavailable) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    *unavailable = update_mode_problem_locked(esp_timer_get_time());
    const unsigned seconds = update_mode_seconds();
    xSemaphoreGive(state_lock);
    return seconds;
}

const char *listener_set_update_mode(bool enable) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const char *why = enable ? update_mode_problem_locked(esp_timer_get_time()) : nullptr;
    if (!why) update_mode_until = enable ? esp_rtc_get_time_us() + UPDATE_MODE_US : 0;
    xSemaphoreGive(state_lock);
    return why;
}

static const char *firmware_problem_locked(int64_t now) {
    // A bench S3 may be updated before it has ever seen an inverter.
    const auto &s = decoder.state();
    const bool bench = s.last_multi < 0 && s.last_master < 0 && !requester.settings_busy() && !requester.on();
    if (bench) return nullptr;
    if (update_mode_seconds()) return update_mode_problem_locked(now);
    // These are the same strict conditions used before the reservation existed.
    // Return a stable literal from this one locked snapshot, rather than trying
    // to reconstruct the reason after a transient condition has recovered.
    // An owner-started update is a controller restart. The unit is powered from VE.Bus, so it must update
    // while connected, on any inverter firmware, grid state, mode or access level. Like a manual restart, it
    // waits only for running inverter operations and for anything brain_zero switched to be released.
    if (requester.settings_busy()) return "An inverter settings, charger or control operation is running.";
    if (requester.on()) return "An inverter test is running.";
    if (ac_input.requested) return "AC input disconnection is requested.";
    const auto &ac_wire = requester.ac_input_wire();
    if (ac_wire.wanted || ac_wire.sent_value == 1 || ac_wire.actual(now) == 1) return "AC input is disconnected.";
    if (pv_disable.requested) return "PV disable is requested.";
    const auto &pv_wire = requester.pv_wire();
    if (pv_wire.supported && pv_wire.actual(now) != 0) return "PV operation is disabled or its status is stale.";
    return nullptr;
}

static bool firmware_safe_locked(int64_t now) { return firmware_problem_locked(now) == nullptr; }

const char *listener_firmware_problem() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const char *problem = system_restart_at >= 0 ? "A controller restart is pending." :
                          firmware_problem_locked(esp_timer_get_time());
    xSemaphoreGive(state_lock);
    return problem;
}

bool listener_firmware_allowed() { return listener_firmware_problem() == nullptr; }

const char *listener_firmware_download_begin() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const char *problem = firmware_download_reserved ? "A firmware download is already reserved." :
                          system_restart_at >= 0 ? "A controller restart is pending." :
                          firmware_problem_locked(esp_timer_get_time());
    if (!problem) firmware_download_reserved = true;
    xSemaphoreGive(state_lock);
    return problem;
}

void listener_firmware_download_end() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    firmware_download_reserved = false;
    xSemaphoreGive(state_lock);
}

#ifdef BRAIN_ZERO_BLE
static const char *maintenance_queue(firmware_maintenance::Action action, const firmware_release::Build *build) {
    if (const char *why = listener_firmware_problem()) return why;
    const auto ota = firmware_ota::status();
    const auto *running = esp_ota_get_running_partition();
    if (!running || ota.trial || ota.staged || ota.queued != firmware_ota::Action::NONE || firmware_ota::uploading())
        return "Finish the current firmware update before checking GitHub.";
    if (const char *why = firmware_maintenance::state().prepare(firmware_maintenance::record(), action, build,
                                                               running->address, diagnostics::RELEASE_VERSION)) return why;
    pending_trigger = action == firmware_maintenance::Action::CHECK ? Cause::MAINTENANCE_CHECK : Cause::MAINTENANCE_DOWNLOAD;
    system_restart_maintenance = true;
    system_restart_at = esp_timer_get_time() + 1500000;
    system_restart_message = "Preparing firmware update.";
    return nullptr;
}
static const char *maintenance_request_problem() {
    if (restart_bluetooth_guard.restoring()) return "Finish the current firmware update first.";
    if (!firmware_release_job::worker_idle()) return "A GitHub firmware operation is already in progress.";
    const auto ota = firmware_ota::status();
    if (!ota.max_bytes || ota.trial || ota.staged || ota.queued != firmware_ota::Action::NONE || firmware_ota::uploading())
        return "Finish the current firmware update before checking GitHub.";
    const auto maintenance = firmware_maintenance::status(millis());
    if (maintenance.pending || (maintenance.active && strcmp(maintenance.phase, "available")))
        return "A GitHub firmware operation is already in progress.";
    return nullptr;
}
bool listener_firmware_bluetooth_allocated() {
#ifdef BRAIN_ZERO_INSTALLER
    if (installer_ble::allocated()) return true;
#endif
    return battery_ble::allocated();
}
const char *listener_firmware_release_check() {
    if (const char *why = maintenance_request_problem()) return why;
    if (listener_firmware_bluetooth_allocated()) return maintenance_queue(firmware_maintenance::Action::CHECK, nullptr);
    firmware_maintenance::state().activity(millis());
    return firmware_release_job::check(diagnostics::RELEASE_VERSION, firmware_ota::status().max_bytes);
}
const char *listener_firmware_release_stage(const char *tag) {
    if (const char *why = maintenance_request_problem()) return why;
    firmware_release::Build build;
    if (const char *why = firmware_release_job::selection(tag, build)) return why;
    if (listener_firmware_bluetooth_allocated()) return maintenance_queue(firmware_maintenance::Action::STAGE, &build);
    const char *why = firmware_release_job::stage(tag, listener_firmware_download_begin, listener_firmware_download_end);
    if (!why) firmware_maintenance::state().activity(millis());
    return why;
}
const char *listener_firmware_maintenance_cancel() {
    auto &maintenance = firmware_maintenance::state();
    if (maintenance.pending() && system_restart_maintenance) {
        pending_trigger = Cause::NONE;
        system_restart_at = -1; system_restart_maintenance = false;
        if (system_restart_shutdown) web::cancel_recovery_restart();
        system_restart_shutdown = false;
        maintenance.abort_request(firmware_maintenance::record());
        restart_bluetooth_guard.cancel(restart_bluetooth_hooks);
        return nullptr;
    }
    if (!maintenance.active()) return "No firmware upload is in progress.";
    maintenance.cancel();
    return nullptr;
}
void listener_firmware_maintenance_discarded() { firmware_maintenance::state().discarded(millis()); }
static const char *maintenance_check() {
    const auto ota = firmware_ota::status();
    if (ota.trial || ota.staged || ota.queued != firmware_ota::Action::NONE || firmware_ota::uploading())
        return "Finish the current firmware update before checking GitHub.";
    return firmware_release_job::check(diagnostics::RELEASE_VERSION, ota.max_bytes);
}
static const char *maintenance_stage(const firmware_release::Build &build) {
    return firmware_release_job::resume_stage(build, listener_firmware_download_begin, listener_firmware_download_end);
}
static bool maintenance_resume_ble() {
    return system_restart_at < 0 && battery_ble::apply(battery_settings.ble);
}
static void maintenance_poll() {
    if (!firmware_maintenance::state().active()) return;
    using Job = firmware_maintenance::Job;
    const char *phase = firmware_release_job::status().phase;
    Job job = !strcmp(phase, "checking") ? Job::CHECKING : !strcmp(phase, "available") ? Job::AVAILABLE :
              !strcmp(phase, "current") ? Job::CURRENT : !strcmp(phase, "downloading") ? Job::DOWNLOADING :
              !strcmp(phase, "staged") ? Job::STAGED : !strcmp(phase, "error") ? Job::ERROR : Job::IDLE;
    if (firmware_ota::status().staged) job = Job::STAGED;
    const firmware_maintenance::Poll input{millis(), WiFi.status() == WL_CONNECTED && time(nullptr) >= 1704067200,
        firmware_release_job::worker_idle() && !firmware_ota::uploading(), listener_firmware_problem(), job};
    const firmware_maintenance::Hooks hooks{maintenance_check, maintenance_stage, firmware_release_job::cancel,
                                           maintenance_resume_ble};
    firmware_maintenance::state().poll(firmware_maintenance::record(), input, hooks);
}

#endif
const char *listener_firmware_restart(firmware_ota::Action action) {
#ifdef BRAIN_ZERO_BLE
    if (restart_bluetooth_guard.restoring()) return "Finish the current firmware update first.";
#endif
    if (!listener_firmware_allowed()) return "Connect mains and wait for inverter operations to finish.";
    if (const char *why = firmware_ota::queue(action)) return why;
    pending_trigger = action == firmware_ota::Action::INSTALL ? Cause::INSTALL : Cause::ROLLBACK;
    system_restart_firmware = true;
    system_restart_at = esp_timer_get_time() + 1500000;
    system_restart_message = "Firmware restart queued";
    return nullptr;
}

// New ESS settings: saved at once, or (Home Assistant's commands) within ESS_SAVE_MS, to spare flash.
// From the Arduino loop task
// (page, UART0 or MQTT) only. False, with the reason, if any value is out of range.
static bool validate_ess_edit(const ess::Settings &s, char *why, size_t cap) {
    if (!requester.runtime_allowed()) {
        snprintf(why, cap, "ESS changes require Control my inverter");
        return false;
    }
    if (!ess::validate(s, why, cap)) return false;
    const auto limits = listener_model_limits();
    if (!ess::limits_allow_edit(ess_settings, s, limits)) {
        snprintf(why, cap, "A requested value is outside the inverter's supported range");
        return false;
    }
    return true;
}

static bool store_ess(const ess::Settings &s, char *why, size_t cap, bool save_now, bool legacy_zone) {
    const bool tz_changed = strcmp(s.tz, ess_settings.tz) != 0;
    const bool use_legacy_zone = legacy_zone && (tz_changed || time_zone);
    const bool voltage_changed = s.voltage_hold_cv != ess_settings.voltage_hold_cv;
    bool latched = false;
    if (voltage_changed) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        latched = s.voltage_hold_cv && policy.voltage_latched();
        xSemaphoreGive(state_lock);
        if (prefs.putUInt("volthold", s.voltage_hold_cv | (latched ? VOLTAGE_HOLD_LATCHED : 0)) != sizeof(uint32_t)) {
            snprintf(why, cap, "Battery voltage hold storage failed");
            return false;
        }
    }
#ifdef BRAIN_ZERO_BLE
    if (s.voltage_release_cv != ess_settings.voltage_release_cv &&
        prefs.putUInt("voltrel", s.voltage_release_cv) != sizeof(uint32_t)) {
        snprintf(why, cap, "Battery voltage release storage failed");
        return false;
    }
#endif
    if (s.charge_input_da != ess_settings.charge_input_da &&
        prefs.putInt("chargeinput", s.charge_input_da) != sizeof(int32_t)) {
        snprintf(why, cap, "Charging input-current limit could not be saved");
        return false;
    }
    const bool schedule_grid_changed = s.schedule_grid_mask != ess_settings.schedule_grid_mask;
    const uint8_t grid_options = s.schedule_grid_mask | (s.grid_ct ? 0x20 : 0) |
                                 (s.block_grid_charge ? 0x40 : 0) | (s.converter_cap ? 0x80 : 0);
    if ((schedule_grid_changed || s.converter_cap != ess_settings.converter_cap ||
         s.grid_ct != ess_settings.grid_ct || s.block_grid_charge != ess_settings.block_grid_charge) &&
        prefs.putUChar("schedgrid", grid_options) != sizeof(uint8_t)) {
        snprintf(why, cap, "Schedule grid setting storage failed");
        return false;
    }
    if (use_legacy_zone && (!manual_time_zone || time_zone) && !save_time_zone(nullptr, true)) {
        snprintf(why, cap, "Time zone storage failed");
        return false;
    }
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (voltage_changed) {
        policy.restore_voltage_hold(s.voltage_hold_cv, latched);
        voltage_hold_dirty = false;
    }
    bool schedule_changed = schedule_grid_changed || tz_changed || use_legacy_zone;
    for (int i = 0; i < ess::SCHEDULES; i++) {
        const auto &a = s.schedule[i];
        const auto &b = ess_settings.schedule[i];
        if (a.soc != b.soc) policy.schedule_changed();
        schedule_changed = schedule_changed || a.enabled != b.enabled || a.day != b.day ||
            a.start_s != b.start_s || a.duration_s != b.duration_s || a.soc != b.soc;
    }
    if (schedule_changed) policy.reset_schedule_hold();
    ess_settings = s;
    if (use_legacy_zone) {
        time_zone = nullptr;
        manual_time_zone = true;
    }
    if (tz_changed) {
        setenv("TZ", s.tz, 1);
        tzset();
    }
    decide_now = true;
    xSemaphoreGive(state_lock);
    if (save_now) {
        save_settings(s);
        ess_dirty = false;
        ess_saved_ms = millis();
    } else {
        ess_dirty = true;
    }
    return true;
}

// Wait for startup or an automatic charger read before the first send only.
static bool start_ct_save(CtSave &job, char *why, size_t cap) {
    const auto now = esp_timer_get_time();
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool waiting = requester.grid_ct_starting(now);
    const bool started = !waiting && requester.set_grid_ct(now, job.requested.grid_ct, job.bus, why, cap);
    xSemaphoreGive(state_lock);
    if (waiting && now < job.start_deadline) { job.retry_at = now + 250000; return true; }
    job.retry_at = 0;
    if (waiting) snprintf(why, cap, "The inverter is still starting. Try Save again when it is online.");
    return started;
}

bool listener_ess_set(const ess::Settings &s, char *why, size_t cap, bool save_now, bool legacy_zone,
                      uint32_t *ct_job, bool verify_ct) {
    if (ct_save && ct_save->pending) {
        snprintf(why, cap, "Wait for the inverter CT change to finish");
        return false;
    }
    if (!validate_ess_edit(s, why, cap)) return false;
    if (!verify_ct && s.grid_ct == ess_settings.grid_ct) return store_ess(s, why, cap, save_now, legacy_zone);

    std::unique_ptr<CtSave> job(new (std::nothrow) CtSave{});
    if (!job) { snprintf(why, cap, "Insufficient memory to save the CT setting"); return false; }
    job->requested = s;
    job->id = esp_random() | 1u;
    job->pending = true;
    job->save_now = save_now;
    job->legacy_zone = legacy_zone;
    job->start_deadline = esp_timer_get_time() + 25000000;
    if (!start_ct_save(*job, why, cap)) return false;
    if (ct_job) *ct_job = job->id;
    ct_save = std::move(job);
    return true;
}

// Complete the save even when the phone disconnects after submitting it.
static void finish_ct_save() {
    if (!ct_save || !ct_save->pending) return;
    auto &job = *ct_save;
    if (job.retry_at) {
        if (esp_timer_get_time() >= job.retry_at && !start_ct_save(job, job.bus.message, sizeof job.bus.message))
            job.pending = false;
        return;
    }
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool finished = job.bus.finished;
    xSemaphoreGive(state_lock);
    if (!finished) return;
    if (job.bus.confirmed) {
        job.saved = store_ess(job.requested, job.bus.message, sizeof job.bus.message, job.save_now, job.legacy_zone);
        if (job.saved) snprintf(job.bus.message, sizeof job.bus.message, "ESS saved. Inverter CT %s.", job.requested.grid_ct ? "enabled" : "disabled");
    }
    job.pending = false;
}

const char *listener_ct_save(uint32_t &id, const char *&message) {
    id = ct_save ? ct_save->id : 0;
    message = !ct_save ? "" : ct_save->retry_at ? "Waiting for the inverter…" : ct_save->pending ? "Checking the inverter CT setting…" : ct_save->bus.message;
    return !ct_save ? "idle" : ct_save->pending ? "pending" : ct_save->saved ? "done" : "failed";
}

// The MQTT settings, for the MQTT page; and new ones from it: checked, saved and put in force.
void listener_mqtt(ha::Settings &out) { out = mqtt_settings; }

bool listener_mqtt_set(const ha::Settings &s, char *why, size_t cap) {
    if (!ha::validate(s, why, cap)) return false;
    mqtt_settings = s;
    save_mqtt(s);
    mqtt_link::apply(s);
    return true;
}

void listener_battery_input(external_battery::View &out) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    out = battery_view(esp_timer_get_time());
    xSemaphoreGive(state_lock);
}

#ifdef BRAIN_ZERO_BLE
void listener_selected_battery(external_battery::View &out) {
    xSemaphoreTake(state_lock,portMAX_DELAY);out=policy_battery_view(esp_timer_get_time());xSemaphoreGive(state_lock);
}
void listener_bms_settings(BatterySettings &out) {
    xSemaphoreTake(state_lock,portMAX_DELAY);out=battery_settings;xSemaphoreGive(state_lock);
}
const char *listener_bms_guard(battery_control::View &out) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    out = bms_guard_view;
    const char *layout = requester.ess_layout_status(esp_timer_get_time());
    xSemaphoreGive(state_lock);
    return layout;
}
bool listener_bms_set(BatterySettings next,char *why,size_t cap) {
    if (firmware_maintenance::state().active() || firmware_maintenance::state().pending() ||
        system_restart_at >= 0 || restart_bluetooth_guard.restoring()) {
        snprintf(why,cap,"Finish the current firmware update first."); return false;
    }
    const char *error=nullptr;
    if(!battery_ble::normalize(next.ble,&error)) {snprintf(why,cap,"%s",error?error:"Invalid Bluetooth settings");return false;}
    if(!battery_control::valid(next.control,why,cap))return false;
    if ((next.control.limited_charge_w != battery_settings.control.limited_charge_w ||
         (next.control.charge_guard && !battery_settings.control.charge_guard)) &&
        next.control.limited_charge_w && int(next.control.limited_charge_w) > listener_model_limits().charge_w) {
        snprintf(why,cap,"A requested value is outside the inverter's supported range"); return false;
    }
    if(!next.ble.enabled && (next.control.charge_guard || next.control.soc_source!=battery_control::SocSource::EXISTING)) {
        snprintf(why,cap,"Enable Bluetooth before selecting a battery control source");return false;
    }
    const auto source=next.control.soc_source;
    if((source==battery_control::SocSource::JK || source==battery_control::SocSource::BANK || next.control.charge_guard) && !next.ble.jk_address[0]) {
        snprintf(why,cap,"Configure the JK Bluetooth address first");return false;
    }
    if((source==battery_control::SocSource::PACE || source==battery_control::SocSource::BANK || next.control.charge_guard) && !next.ble.pace_address[0]) {
        snprintf(why,cap,"Configure the PACE bridge Bluetooth address first");return false;
    }
    if(prefs.putBytes("bms",&next,sizeof next)!=sizeof next) {snprintf(why,cap,"Could not save battery settings");return false;}
    xSemaphoreTake(state_lock,portMAX_DELAY);
    battery_settings=next;bms_inputs={};bms_guard.reset();decide_now=true;
    xSemaphoreGive(state_lock);
    if(!battery_ble::apply(next.ble)) {snprintf(why,cap,"Battery settings saved; Bluetooth could not start. Check diagnostics.");return false;}
    mqtt_link::announce_batteries();
    return true;
}

#endif
bool listener_battery_input_enabled(bool value, char *why, size_t cap) {
    external_battery::View current; listener_battery_input(current);
    if (current.enabled == value) return true;
    if (prefs.putBool("extbat", value) != 1) {
        snprintf(why, cap, "Could not save settings."); return false;
    }
    xSemaphoreTake(state_lock, portMAX_DELAY);
    battery_input.enabled(value); decide_now = true;
    xSemaphoreGive(state_lock);
    return true;
}

void listener_battery_input_connection(bool connected) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    battery_input.connected(connected);
    xSemaphoreGive(state_lock);
}

bool listener_battery_input_message(const char *payload, size_t size, bool retained,
                                    int64_t queued_at, const char **why) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool ok = battery_input.accept(payload, size, retained, queued_at, esp_timer_get_time(),
                                          double(time(nullptr)), why);
    if (ok) decide_now = true;
    xSemaphoreGive(state_lock);
    return ok;
}

void listener_ess_lease(ess_lease::View &out) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    out = transient_charge.view(esp_timer_get_time());
    xSemaphoreGive(state_lock);
}
const char *listener_ess_lease_set(const char *id, uint32_t ttl_s, int charge_w) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto now = esp_timer_get_time();
    const auto &st = decoder.state();
    const auto limits = detected_limits(st, now);
    const char *error = !requester.runtime_allowed() ? "Requires Control my inverter" : charge_w > 0 && charge_w > limits.charge_w ? "A requested value is outside the inverter's supported range"
        : transient_charge.set(id, ttl_s, charge_w, now);
    if (!error) decide_now = true;
    xSemaphoreGive(state_lock);
    return error;
}
const char *listener_ess_lease_clear(const char *id) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const char *error = transient_charge.clear(id, esp_timer_get_time());
    if (!error) decide_now = true;
    xSemaphoreGive(state_lock);
    return error;
}

// Start a backup or read the connected MultiPlus-II's setup settings.
bool listener_settings_read(bool inspection) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const bool ok = (!uploader || !uploader->busy()) && requester.read_settings(esp_timer_get_time(), inspection);
    xSemaphoreGive(state_lock);
    return ok;
}

void listener_settings(vebus::Requester::SettingsRead &out, web::InverterSetupView *setup) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    out = requester.settings();
    if (setup) {
        const int64_t now = esp_timer_get_time();
        const int64_t epoch = requester.controls_invalidated_at();
        const auto &state = decoder.state();
        const bool ready = requester.inspection_ready(now);
        const bool identity_live = state.bus_fresh(now) && state.inverter_firmware_at != vebus::NEVER &&
                                   state.inverter_firmware_at >= epoch && state.inverter_firmware_at <= now;
        const uint32_t firmware = ready ? out.firmware : identity_live ? state.inverter_firmware : 0;
        const auto *model = multiplus_ii::find(firmware);
        if (model) {
            setup->model = model->name;
            setup->nominal_voltage = model->nominal_voltage;
            setup->ess_setpoint_ram = requester.ess_discovered_ram(now);
        }
        setup->ess_layout = requester.ess_layout_status(now);
        setup->can_upload = !requester.settings_write_firmware_gate(now);
        if (out.inspection && out.active) setup->status = "reading";
        else if (ready) setup->status = "ready";
        else if (firmware && !model) setup->status = "unsupported";
        else if (out.inspection && out.done) {
            setup->status = out.started < epoch || !out.problem ? "stale" : "incomplete";
        }
    }
    xSemaphoreGive(state_lock);
}

// Encode directly from the verified read. A loaded upload can leave too little
// contiguous heap for a second SettingsRead. The HTTP send happens after unlock.
size_t listener_build_settings_file(uint8_t *data, size_t capacity, char *serial, size_t serial_size,
                                    const char **why) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto &read = requester.settings();
    size_t bytes = 0;
    if (rvsc::ready(read, why)) {
        const time_t now = time(nullptr);
        const uint32_t saved = now > 1767225600 ? uint32_t(now - (esp_timer_get_time() - read.finished) / 1000000) : 0;
        bytes = rvsc::build(read, saved, data, capacity);
        snprintf(serial, serial_size, "%s", read.serial);
    }
    xSemaphoreGive(state_lock);
    return bytes;
}

// Writing a settings file (upload.h), from the Multi settings page. A file loaded is parsed; unless the
// Multi was read in the last 5 minutes a read starts, so the page can show what the file would change.
bool listener_upload_load(const uint8_t *data, size_t n, const char *name, char *why, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (!uploader) uploader.reset(new (std::nothrow) upload::Uploader);
    if (!uploader) {
        xSemaphoreGive(state_lock);
        snprintf(why, cap, "Not enough memory to load a VEConfigure file");
        return false;
    }
    bool ok = uploader->load(data, n, name, why, cap);
    if (!ok && uploader->state() == upload::EMPTY) {
        uploader->clear();
        uploader.reset();
    }
    int64_t now = esp_timer_get_time();
    const vebus::Requester::SettingsRead &r = requester.settings();
    if (ok && !r.active && (r.inspection || !r.done || now - r.finished > READ_FRESH_US)) requester.read_settings(now);
    xSemaphoreGive(state_lock);
    return ok;
}

// Starts the job: refused at once unless this ESP32 is the bus master; the job reads the Multi again,
// checks the file against that read, writes, and reads back.
bool listener_upload_start(char *why, size_t cap, bool access_only) {
    using CtlState = vebus::Requester::CtlState;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    int64_t now = esp_timer_get_time();
    CtlState s = requester.control_state(now);
    const char *w = "no file loaded";
    bool ok = false;
    if (!requester.settings_allowed()) {
        snprintf(why, cap, "Monitor only blocks inverter settings changes");
    } else if (s == CtlState::PAUSED) {
        snprintf(why, cap, "another master (the MK3) is on the bus: stop Venus's VE.Bus service or unplug the MK3 first");
    } else if (s != CtlState::POLLING && s != CtlState::CHECKING && s != CtlState::WRITING) {
        snprintf(why, cap, "the controller is %s", requester.control_state_name(now));
    } else if (requester.settings_write_firmware_gate(now)) {
        snprintf(why, cap, "Use VEConfigure to change settings on this inverter firmware");
    } else if (!uploader || !(ok = uploader->start(requester, now, &w, access_only))) {
        snprintf(why, cap, "%s", w);
    }
    xSemaphoreGive(state_lock);
    return ok;
}

bool listener_upload_cancel(char *why, size_t cap) {
    const char *w = "nothing to call off";
    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool ok = uploader && uploader->cancel(&w);
    xSemaphoreGive(state_lock);
    if (!ok) snprintf(why, cap, "%s", w);
    return ok;
}

void listener_upload_clear() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    if (uploader && !uploader->busy()) {
        uploader->clear();
        uploader.reset();
    }
    xSemaphoreGive(state_lock);
}

// Where it stands, with the file checked against the Multi's latest read (while writing: the check the
// job writes by).
void listener_upload(web::UploadView &v) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    int64_t now = esp_timer_get_time();
    upload::State st = uploader ? uploader->state() : upload::EMPTY;
    // Field by field: a whole UploadView as a temporary would sit on the web server's stack.
    v.name[0] = v.serial[0] = v.mk2vsc[0] = v.check_why[0] = 0;
    v.bytes = v.firmware = v.saved = 0;
    v.upload_form = v.checked = v.check_ok = false;
    v.credentials = 0;
    v.protected_changes = v.restart_required = false;
    v.settings = 0;
    v.assistants = v.removes_assistants = v.adds_assistants = false;
    v.assistant_bytes_differ = 0;
    v.assistant_first_differ = -1;
    v.state = upload::Uploader::state_name(st);
    v.busy = uploader && uploader->busy();
    snprintf(v.message, sizeof v.message, "%s", uploader ? uploader->message() : "");
    const vebus::Requester::SettingsRead &r = requester.settings();
    v.read_done = r.done && !r.active && !r.inspection;
    v.read_active = r.active;
    v.read_age_s = r.finished >= 0 ? (now - r.finished) / 1e6f : -1;
    if (st != upload::EMPTY) {
        const rvsc::File &f = uploader->file();
        snprintf(v.name, sizeof v.name, "%s", uploader->name());
        v.bytes = (unsigned)uploader->bytes();
        snprintf(v.serial, sizeof v.serial, "%s", f.serial);
        v.firmware = f.firmware & 0xFFFFFF;
        v.saved = f.saved;
        v.upload_form = f.upload_form;
        v.credentials = f.credentials.count;
        snprintf(v.mk2vsc, sizeof v.mk2vsc, "%s", f.mk2vsc);
        const rvsc::Check *c = nullptr;
        if (st == upload::WRITING) {
            c = &uploader->job_check();
        } else if (v.read_done) {
            c = &uploader->preview(r, (int64_t)time(nullptr));
        }
        if (c) {
            v.checked = true;
            v.check_ok = c->ok;
            snprintf(v.check_why, sizeof v.check_why, "%s", c->why);
            const vebus::Requester::WritePlan &p = c->plan;
            v.settings = c->ok ? p.settings : 0;
            for (int i = 0; i < v.settings; i++) {
                v.id[i] = p.setting_id[i];
                v.from[i] = r.s[p.setting_id[i]].value;
                v.to[i] = p.setting_value[i];
            }
            v.assistants = c->ok && (p.assistants || p.change_assistant_state);
            v.protected_changes = p.required_access != 0;
            v.restart_required = p.restart;
            v.removes_assistants = c->removes_assistants;
            v.adds_assistants = c->adds_assistants;
            v.assistant_bytes_differ = c->assistant_bytes_differ;
            v.assistant_first_differ = c->assistant_first_differ;
        }
    }
    vebus::Requester::CtlState cs = requester.control_state(now);
    v.master = cs == vebus::Requester::CtlState::POLLING || cs == vebus::Requester::CtlState::CHECKING ||
               cs == vebus::Requester::CtlState::WRITING;
    v.ctl = requester.control_state_name(now);
    const vebus::Requester::WriteJob &j = requester.write_job();
    v.write_active = j.active;
    v.write_step = vebus::Requester::write_step_name(j.step);
    v.write_progress = vebus::Requester::write_progress(j, requester.write_plan());
    v.settings_written = j.settings_written;
    v.records_written = j.records_written;
    v.write_index = j.index;
    v.access_only = uploader && uploader->access_only();
    v.authorized = j.authorized;
    v.access_requests = j.access_requests;
    v.access_reply = j.access_reply;
    v.config_sends = j.config_sends;
    v.reset_sends = j.reset_sends;
    xSemaphoreGive(state_lock);
}

void listener_state(vebus::State &out, faults::Report *report) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    out = decoder.state();
    if (report) *report = requester.fault_report();
    xSemaphoreGive(state_lock);
}

void listener_state(vebus::State &out) { listener_state(out, nullptr); }

#ifdef BRAIN_ZERO_MP2_BENCH
#include "mp2_bench_preflight.h"
const char *listener_mp2_bench_observation() {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto now = esp_timer_get_time();
    const auto &read = requester.settings();
    const auto &st = decoder.state();
    const char *why = nullptr;
    const bool current = st.bus_fresh(now) && read.started >= requester.controls_invalidated_at() &&
        read.started >= 0 && read.finished >= read.started && read.finished <= now &&
        now - read.finished < 30000000 && st.inverter_firmware_at >= read.started &&
        st.inverter_firmware_at <= now && read.firmware == st.inverter_firmware && rvsc::ready(read, &why);
    const char *result = mp2_bench::classify(current, read.serial, read.unit_id, read.firmware);
    xSemaphoreGive(state_lock);
    return result;
}
#endif

const warnings::History &listener_warning_history() { return warning_history; }
const warnings::Live &listener_warning_status() { return warning_live; }

static void save_warning_history() {
    if (!warning_history.dirty) return;
    const auto &data = warning_history.data;
    if (prefs.putBytes(WARNING_HISTORY_KEY, &data, sizeof data) == sizeof data) warning_history.dirty = false;
}

static void sample_warning_history() {
    static uint32_t sampled_ms = 0, saved_ms = 0;
    const uint32_t ms = millis();
    if (ms - sampled_ms < 250) return;
    sampled_ms = ms;
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    const auto &state = decoder.state();
    warning_live = warnings::decode(state, now, requester.fault_report());
    warning_live.levels[warnings::AC_NOT_ACCEPTED] =
        input_watch.sample(state, warning_live, now, ac_input.requested, requester.ac_input_wire().actual(now));
    xSemaphoreGive(state_lock);
    const time_t utc = time(nullptr);
    warning_history.observe(warning_live, {utc >= CLOCK_SET_AFTER ? uint32_t(utc) : 0u, uint32_t(now / 1000000), system_boot_id});
    if (warning_history.dirty && ms - saved_ms >= MEMORY_SAVE_MS) {
        saved_ms = ms;
        save_warning_history();
    }
}

// Strict snapshot: in particular do not call watch_charger(), which queues reads.
void listener_diagnostics(diagnostics::Cache &v) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    v.now = esp_timer_get_time(); v.policy_at = policy_sample_at;
    v.charger = requester.charger_view(v.now);
    v.faults = requester.fault_report();
    if(!v.faults.firmware)v.faults.firmware=requester.ac_input_wire().firmware;
    v.led_code=faults::led_code(decoder.state(),v.now);
#ifdef BRAIN_ZERO_BLE
    v.external_battery = policy_battery_view(v.now);
#else
    v.external_battery = battery_view(v.now);
#endif
    const auto &soc = decoder.state().soc; const auto &sync = requester.soc_sync();
    v.own_soc_valid = fresh(soc,v.now,SOC_FRESH_US); v.own_soc = soc.v;
    v.sync_target = sync.target_soc; v.sync_sent = sync.soc_sent;
    v.sync_age_s = sync.last_soc<0?-1:float(v.now-sync.last_soc)/1e6f;
    v.sync_verified = v.external_battery.sync_verified;
    v.max_charge_w=ess_settings.max_charge_w; v.max_discharge_w=ess_settings.max_discharge_w;
    v.max_import_w=ess_settings.max_import_w; v.max_feed_in_w=ess_settings.max_feed_in_w;
    v.safety_max_w=ess_settings.safety_max_w; v.minimum_soc=ess_settings.min_soc;
    v.frame_errors=stats.frame_err; v.parity_errors=stats.parity_err;
    v.fifo_overflows=stats.fifo_ovf; v.buffer_full=stats.buf_full; v.oversize=stats.oversize;
    xSemaphoreGive(state_lock);
}

bool listener_fault_report_read(char *why,size_t cap) {
    xSemaphoreTake(state_lock,portMAX_DELAY);
    bool ok=requester.read_fault_report(esp_timer_get_time(),why,cap);
    xSemaphoreGive(state_lock);
    return ok;
}

size_t listener_tx_json(char *out, size_t cap) {
    xSemaphoreTake(state_lock, portMAX_DELAY);
    size_t n = requester.to_json(esp_timer_get_time(), out, cap);
    xSemaphoreGive(state_lock);
    return n;
}

void setup() {
    const auto *boot_slot = esp_ota_get_running_partition();
    last_trigger = restart_trigger::take(brain_zero_restart_record, esp_reset_reason() == ESP_RST_SW && boot_slot,
                                         boot_slot ? boot_slot->subtype : 0, esp_rtc_get_time_us());
    factory_data::resume_erase();  // before anything opens Preferences
    system_boot_id = esp_random();
    ac_input.revision=system_boot_id;
    pv_disable.revision=system_boot_id;
    // The transceiver's driver stays off unless one of our frames is going out.
    gpio_set_level((gpio_num_t)DE_PIN, 0);
    gpio_config_t de = {};
    de.pin_bit_mask = 1ULL << DE_PIN;
    de.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&de));
    gpio_set_level((gpio_num_t)DE_PIN, 0);

    state_lock = xSemaphoreCreateMutex();
    commands = xQueueCreate(4, sizeof(Command));
    prefs.begin("ess", false);
    grid_peak.restore_low_heat(prefs.getUChar("lowheat",0));
    saved_low_heat = grid_peak.low_heat();
    load_settings();
    using Access = vebus::Requester::Access;
    const Access legacy = ess_settings.enabled ? Access::CONTROL :
        prefs.isKey("settings") ? Access::SETTINGS : Access::MONITOR;
    const auto access = prefs.getUChar("invaccess", static_cast<uint8_t>(legacy));
    if (!prefs.isKey("invaccess")) prefs.putUChar("invaccess", access);
    requester.set_access(access <= static_cast<unsigned>(Access::CONTROL) ? static_cast<Access>(access) : Access::MONITOR);
    warning_history.revision = system_boot_id;
    warnings::Stored saved_warnings;
    if (prefs.getBytesLength(WARNING_HISTORY_KEY) == sizeof saved_warnings &&
        prefs.getBytes(WARNING_HISTORY_KEY, &saved_warnings, sizeof saved_warnings) == sizeof saved_warnings) {
        warning_history.restore(saved_warnings);
    }
    setenv("TZ", ess_settings.tz, 1);
    tzset();
#ifdef BRAIN_ZERO_BLE
    Serial0.setTxBufferSize(2048);  // diagnostics drop on backpressure; VE.Bus never waits for this ring
#else
    Serial0.setTxBufferSize(16384);
#endif
    Serial0.begin(OUT_BAUD);
#ifdef BRAIN_ZERO_BLE
    Serial.setTxBufferSize(2048);
    Serial.setTxTimeoutMs(0);  // debug_log also checks connection and free space before writing
#else
    Serial.setTxBufferSize(16384);
    Serial.setTxTimeoutMs(0);  // never block when nothing reads the USB port
#endif
    Serial.begin(115200);

    uart_config_t cfg = {};
    cfg.baud_rate = BAUD;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_APB;  // 80 MHz / 320 = 250,000 baud exactly
    ESP_ERROR_CHECK(uart_driver_install(BUS, 8192, 0, 64, &events, 0));
    ESP_ERROR_CHECK(uart_param_config(BUS, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(BUS, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    if (VEBUS_INVERT_RX) ESP_ERROR_CHECK(uart_set_line_inverse(BUS, UART_SIGNAL_RXD_INV | UART_SIGNAL_TXD_INV));
    ESP_ERROR_CHECK(uart_set_rx_timeout(BUS, RX_TIMEOUT_BYTES));
    ESP_ERROR_CHECK(uart_set_rx_full_threshold(BUS, 64));
    ESP_ERROR_CHECK(uart_set_tx_idle_num(BUS, 0));  // the rest of a frame follows the address pause at once

    say("# vebus_listener: UART1 RX=GPIO%d TX=GPIO%d DE=GPIO%d, %d baud 8N1%s; controller %s\n", RX_PIN, TX_PIN,
        DE_PIN, BAUD, VEBUS_INVERT_RX ? ", RX and TX inverted" : "",
        VEBUS_CONTROL_AT_BOOT ? "on: polls when no other master is heard, runs ESS only when set to"
                              : "off until \"ctl on\"");
    int schedules = 0;
    for (const ess::Schedule &w : ess_settings.schedule) schedules += w.enabled;
    say("# ess settings: %s, %s, minimum SOC %.0f %%, grid setpoint %+d W (+ = import), safety cap %d W, %d of %d "
        "charge schedules on, time zone %s\n",
        ess_settings.enabled ? "run ESS from here" : "ESS from here off", ess::mode_name(ess_settings.mode),
        ess_settings.min_soc, ess_settings.grid_setpoint_w, ess_settings.safety_max_w, schedules, ess::SCHEDULES,
        ess_settings.tz);
    requester.monitor_alarm_status(true);
    requester.control(VEBUS_CONTROL_AT_BOOT);
    firmware_ota::begin();
#ifdef BRAIN_ZERO_BLE
    const auto *running = esp_ota_get_running_partition();
    firmware_maintenance::state().boot(firmware_maintenance::record(), esp_reset_reason() == ESP_RST_SW,
                                      running ? running->address : 0, diagnostics::RELEASE_VERSION, millis());
    if (!firmware_maintenance::state().active()) update_mode_until = 0;
#else
    update_mode_until = 0;
#endif
    // Wi-Fi runs on core 0, so the bus task goes on core 1 with UART1's interrupt (set up here).
    bus_text = xStreamBufferCreate(BUS_TEXT_BYTES, 1);
    xTaskCreatePinnedToCore(bus_task, "vebus", 8192, nullptr, 20, nullptr, 1);
    web::begin();
    configTzTime(ess_settings.tz, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    mqtt_link::begin(mqtt_settings);
#ifdef BRAIN_ZERO_BLE
    battery_ble::begin(battery_settings.ble, firmware_maintenance::state().active());
#endif
}

void loop() {
    // Both web handlers and cleanup run on this task. Detach from RX under its lock.
    if (recording.rows && esp_timer_get_time() - recording.start > bus_recorder::DURATION_US + 30000000) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        auto *storage = recording.rows;
        recording.rows = nullptr;
        xSemaphoreGive(state_lock);
        free(storage);
    }
    write_bus_text();
    // Not in the bus task: describing Wi-Fi waits for the Wi-Fi driver.
    static int64_t next_stats = STATS_US;
    const int64_t stats_now = esp_timer_get_time();
    if (stats_now >= next_stats) {
        print_stats(stats_now);
        next_stats = stats_now + STATS_US;
    }
    finish_ct_save();
    read_commands();
    // Only transitions write flash, outside the VE.Bus task.
    xSemaphoreTake(state_lock, portMAX_DELAY);
    const auto heat = grid_peak.low_heat();
    const bool save_heat = heat != saved_low_heat;
    xSemaphoreGive(state_lock);
    if (save_heat && prefs.putUChar("lowheat",uint8_t(heat)) == 1) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        saved_low_heat = heat;
        decide_now = true;
        xSemaphoreGive(state_lock);
    }
    sample_warning_history();
#ifdef BRAIN_ZERO_BLE
    battery_ble::loop();
    static uint32_t last_bms_sample=0;
    if(millis()-last_bms_sample>=100) {
        sample_bms_cache();
        last_bms_sample=millis();
    }
#endif
    web::loop();
#ifdef BRAIN_ZERO_BLE
    maintenance_poll();
    restart_bluetooth_guard.retry_restore(restart_bluetooth_hooks);
#endif
    mqtt_link::loop();
    static uint32_t last_voltage_save = 0;
    if (voltage_hold_dirty && millis() - last_voltage_save >= 1000) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        const uint32_t hold = ess_settings.voltage_hold_cv | (policy.voltage_latched() ? VOLTAGE_HOLD_LATCHED : 0);
        voltage_hold_dirty = false;
        xSemaphoreGive(state_lock);
        if (prefs.putUInt("volthold", hold) != sizeof hold) voltage_hold_dirty = true;
        last_voltage_save = millis();
    }
    if (ess_dirty && millis() - ess_saved_ms >= ESS_SAVE_MS) {
        ess::Settings s;
        xSemaphoreTake(state_lock, portMAX_DELAY);
        s = ess_settings;
        xSemaphoreGive(state_lock);
        save_settings(s);
        ess_dirty = false;
        ess_saved_ms = millis();
    }
    static uint32_t saved_ms = 0;
    if (memory_dirty && millis() - saved_ms >= MEMORY_SAVE_MS) {
        ess::Memory m;
        xSemaphoreTake(state_lock, portMAX_DELAY);
        m = policy.memory;
        memory_dirty = false;
        xSemaphoreGive(state_lock);
        prefs.putBytes("memory", &m, sizeof m);
        saved_ms = millis();
    }
    if (system_restart_at >= 0 && esp_timer_get_time() >= system_restart_at) {
        xSemaphoreTake(state_lock, portMAX_DELAY);
        const int64_t now = esp_timer_get_time();
        const bool busy = system_restart_wifi ? !wifi_restart_safe_locked(now) :
#ifdef BRAIN_ZERO_BLE
                          (system_restart_firmware || system_restart_maintenance) ? !firmware_safe_locked(now) : manual_restart_busy_locked(now);
#else
                          system_restart_firmware ? !firmware_safe_locked(now) : manual_restart_busy_locked(now);
#endif
        ess::Settings settings = ess_settings;
        ess::Memory memory = policy.memory;
        xSemaphoreGive(state_lock);
        const char *cancelled = nullptr;
        bool save_pending = voltage_hold_dirty;
#ifdef BRAIN_ZERO_BLE
        const auto bluetooth = !busy && !save_pending && !system_restart_wifi
            ? restart_bluetooth_guard.poll(millis(), battery_ble::allocated(), restart_bluetooth_hooks)
            : restart_bluetooth::Result::READY;
#endif
        if (busy || save_pending ||
            (system_restart_shutdown && !web::recovery_restart_ready())) {
            cancelled = system_restart_wifi ? "Wi-Fi restart deferred: grid or controller busy"
                                            : "Restart cancelled: grid, operations or settings storage are not ready";
#ifdef BRAIN_ZERO_BLE
        } else if (bluetooth == restart_bluetooth::Result::FAILED) {
            cancelled = "Restart cancelled: Bluetooth connections did not close.";
        } else if (bluetooth == restart_bluetooth::Result::WAIT) {
            // Keep Wi-Fi alive until both peers have acknowledged disconnect.
            system_restart_at = esp_timer_get_time() + 50000;
#endif
        } else if (!system_restart_shutdown) {
            // Let the browser receive the response and the AP see the station leave.
            // A plain ESP.restart() can leave an unusable association on this AP.
            web::begin_restart_shutdown();
            system_restart_shutdown = true;
            system_restart_at = esp_timer_get_time() + int64_t(wifi_recovery::RESTART_WAIT_MS) * 1000;
        } else if (prefs.putBytes("settings", &settings, ESS_SETTINGS_BYTES) != ESS_SETTINGS_BYTES ||
                   prefs.putBytes("memory", &memory, sizeof memory) != sizeof memory) {
            cancelled = "Restart cancelled: settings storage failed";
        } else {
            save_warning_history();
            if (system_restart_firmware && !firmware_ota::activate()) {
                cancelled = "Firmware restart cancelled. Release BOOT and check the OTA slot.";
            } else {
                if (system_restart_wifi) web::mark_recovery_restart();
                // A restart of an unconfirmed trial boots the previous slot on this two-slot board.
                const auto *target = firmware_ota::status().trial ? esp_ota_get_next_update_partition(nullptr)
                                                                  : esp_ota_get_boot_partition();
                if (target) restart_trigger::remember(brain_zero_restart_record, pending_trigger, target->subtype,
                                                       esp_rtc_get_time_us());
                ESP.restart();
            }
        }
        if (cancelled) {
            pending_trigger = Cause::NONE;
            system_restart_at = -1;
            system_restart_message = cancelled;
            if (system_restart_shutdown) web::cancel_recovery_restart();
            if (system_restart_firmware) firmware_ota::cancel_restart(cancelled);
#ifdef BRAIN_ZERO_BLE
            if (system_restart_maintenance) firmware_maintenance::state().abort_request(firmware_maintenance::record());
            restart_bluetooth_guard.cancel(restart_bluetooth_hooks);
#endif
            system_restart_wifi = system_restart_firmware = false;
#ifdef BRAIN_ZERO_BLE
            system_restart_maintenance = false;
#endif
            system_restart_shutdown = false;
        }
    }
    delay(2);
}
