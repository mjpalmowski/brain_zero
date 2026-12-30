#include "web.h"
#include "installer_ble.h"
#ifdef BRAIN_ZERO_INSTALLER
#include "installer_invite_page.h"
static const char NEARBY_APPROVAL_JS[] PROGMEM =
#include "nearby_approval.inc"
;
#endif
#include "installer_image.h"
#ifdef BRAIN_ZERO_MP2_BENCH
#include "mp2_bench_preflight.h"
#include "mp2_bench_store.h"
#include <mbedtls/sha256.h>
const char *listener_mp2_bench_observation();
#endif
#include "bus_recorder.h"
#include <memory>
#include "factory_data.h"
#include "security_log.h"
#include "local_network.h"
#include "radio_guard.h"
#include <mdns_patched.h>

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include "vc_console.h"
#include <vc_editor_gzip.h>
#include <atomic>
#include <cJSON.h>
#include <mdns.h>
#include <memory>
#include <new>
#include <ping/ping_sock.h>
#include <stdarg.h>
#include <time.h>

#include "device_page.h"
static const char CONSOLE_HTML[] PROGMEM =
#if __has_include(<console_bundle.inc>)
#include <console_bundle.inc>
#else
#include "console_document.inc"
#endif
;
#if __has_include(<console_gzip.h>)
#include <console_gzip.h>
#endif
#include "compatibility_profile.h"
#include "console_auth.h"
#ifdef BRAIN_ZERO_BLE
#include "crash_dump.h"
#endif
#include "controller_time.h"
#include "device_settings.h"
#include "diagnostics.h"
#ifdef BRAIN_ZERO_BLE
#include "debug_log.h"
#endif
#include "diagnostics_page.h"
#include "restart_trigger.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_wifi.h"
#include "brand_assets.h"
#include "esp_timer.h"
#include "firmware_ota.h"
#include "firmware_page.h"
#include "firmware_release_job.h"
#ifdef BRAIN_ZERO_BLE
#include "firmware_maintenance.h"
bool listener_firmware_bluetooth_allocated();
#endif
#include "ha_mqtt.h"
#include "mcp_server.h"
#include "mqtt_link.h"
#include "mqtt_page.h"
#ifdef BRAIN_ZERO_BLE
#include "battery_page.h"
#include "smartsolar_page.h"
#include "smartsolar.h"
#include "smartsolar_ble.h"
#include "battery_mqtt.h"
#endif
#include "multi_page.h"
#include "operating_assets.h"
#include "requester.h"
#include "rvsc.h"
#include "vebus_state.h"
#include "warning_history.h"
#include "wifi_recovery.h"

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

void listener_state(vebus::State &out, faults::Report *report); // cached decoded state and report
const warnings::History &listener_warning_history(); // same Arduino loop as the HTTP handlers
const warnings::Live &listener_warning_status();
bool listener_reset_low_heat();
void listener_diagnostics(diagnostics::Cache &out); // strictly cached, no queued reads
bool listener_fault_report_read(char *why,size_t cap);
size_t listener_tx_json(char *out, size_t cap);  // main.cpp: "\"tx\":{...},\"ctl\":{...}", our own requests
ess::ModelLimits listener_model_limits();
const char *listener_set_inverter_access(unsigned value);
void listener_ess(web::EssView &out);            // main.cpp: the ESS settings and what they do
bool listener_inverter_command(const char *key, const char *value, char *why, size_t cap);
void listener_charger(charger::View &out);
bool listener_charger_read(char *why, size_t cap);
bool listener_charge_power(int watts, int &amps, int64_t &job, char *why, size_t cap);
bool listener_charger_set(const charger::Change &change, char *why, size_t cap);
void listener_assist(charger::View &out);
bool listener_assist_read(char *why, size_t cap);
bool listener_assist_set(const charger::Change &change, char *why, size_t cap);
void listener_system(uint32_t &boot_id, bool &pending, const char *&message);
bool listener_restart(restart_trigger::Cause cause, char *why, size_t cap);
void listener_cancel_manual_restart();
const char *listener_last_restart_trigger();
bool listener_firmware_allowed();
unsigned listener_update_mode(const char **unavailable);
const char *listener_set_update_mode(bool enable);
const char *listener_firmware_problem();
const char *listener_firmware_download_begin();
void listener_firmware_download_end();
const char *listener_firmware_restart(firmware_ota::Action action);
size_t listener_ac_input_json(char *out,size_t cap);
bool listener_ac_input_request(bool ignore,uint32_t base,char *why,size_t cap);
bool listener_ac_input_config(const acinput::Config &c,uint32_t base,char *why,size_t cap);
size_t listener_pv_json(char *out,size_t cap);
bool listener_pv_request(bool disable,uint32_t base,char *why,size_t cap);
bool listener_pv_config(const pvdisable::Config &c,uint32_t base,char *why,size_t cap);
const char *listener_time_zone(bool &manual);
bool listener_time_zone_set(const controller_time::Zone *zone, bool manual, bool first_detection);
void listener_mqtt(ha::Settings &out);           // main.cpp: the MQTT settings
bool listener_settings_read(bool inspection);
void listener_settings(vebus::Requester::SettingsRead &out, web::InverterSetupView *setup);
size_t listener_build_settings_file(uint8_t *data, size_t capacity, char *serial, size_t serial_size,
                                    const char **why);
// main.cpp: writing a settings file to the Multi (upload.h)
bool listener_upload_load(const uint8_t *data, size_t n, const char *name, char *why, size_t cap);
bool listener_upload_start(char *why, size_t cap, bool access_only);
bool listener_upload_cancel(char *why, size_t cap);
void listener_upload_clear();
void listener_upload(web::UploadView &v);
bool listener_mqtt_set(const ha::Settings &s, char *why, size_t cap);  // main.cpp: check, save, reconnect

namespace web {

namespace {

constexpr const char *HOSTNAME = "brain-zero";
constexpr const char *LEGACY_HOSTNAME = "vebus-listener";
constexpr uint32_t MDNS_RETRY_MS = 5000;
WebServer server(80);
Preferences ui_prefs;
device_settings::Network network, candidate;
device_settings::Network setup_network;
bool setup_ap = false;
#ifdef BRAIN_ZERO_INSTALLER
bool installer_with_station = false;
bool wifi_only_invite = false;
uint32_t invite_at = 0, invite_until = 0;
#endif
bool wifi_forget_pending = false;
uint32_t setup_close_at = 0;
device_settings::NetworkTrial network_trial;
String language = "en";
const char *network_notice = "";
bool enabled = false, mdns_up = false, discovery_up = false;
IPAddress served_ip, mdns_alias_ip, unit_alias_ip;
uint32_t served_epoch = 0, mdns_at = 0, cycle_at = 0, wifi_cycles = 0;
enum class Cycle { IDLE, REASSOCIATING, DISCONNECTING, RADIO_OFF };
Cycle cycle = Cycle::IDLE;
RTC_NOINIT_ATTR uint32_t wifi_verified_gateway;
RTC_NOINIT_ATTR uint32_t wifi_gateway_cookie;
uint32_t full_radio_cycles = 0, recovery_heap = 0, recovery_largest = 0;
const char *last_recovery = "none";
constexpr uint32_t WIFI_GATEWAY_VERIFIED = 0x6bca2017;
bool restart_shutdown = false;
std::atomic<uint32_t> wifi_epoch{0};
std::atomic<unsigned> disconnect_reason{0};
std::atomic<unsigned> disconnect_count{0};
wifi_recovery::Policy wifi_policy;
esp_ping_handle_t gateway_ping = nullptr;
uint32_t probe_gateway = 0, probe_at = 0, probe_epoch = 0;
bool probe_pending = false, wait_for_gateway = false;
std::atomic<int> probe_result{0};
EssView view;  // handlers run on the Arduino loop task only

bool load_setup_network(device_settings::Network &result) {
    if (factory_data::setup_network(result)) return true;
#ifdef BRAIN_ZERO_INSTALLER
    const char *key = "installer-ap";
    if (ui_prefs.getBytesLength(key) == sizeof result &&
        ui_prefs.getBytes(key, &result, sizeof result) == sizeof result && device_settings::valid(result)) return true;
#endif
    result = {};
    return false;
}

void start_station() {
    WiFi.setHostname(HOSTNAME);
    if (setup_ap) {
        if (!radio_guard::setup_network(setup_network.ssid, setup_network.password) ||
            !WiFi.mode(WIFI_AP_STA) || !radio_guard::holds() ||
            !WiFi.softAP(setup_network.ssid, setup_network.password, 1, false, 3) || !radio_guard::holds()) {
            WiFi.mode(WIFI_OFF);
            return;
        }
#ifdef BRAIN_ZERO_INSTALLER
        WiFi.setSleep(WIFI_PS_MIN_MODEM); // The installer host lives across AP recovery.
#else
        WiFi.setSleep(false);
#endif
        if (network_trial.testing()) WiFi.begin(candidate.ssid, candidate.password);
#ifdef BRAIN_ZERO_INSTALLER
        else if (invite_until) WiFi.begin(network.ssid, network.password);
#endif
        return;
    }
    // Starting the radio applies the limits (radio_guard.cpp). No joining unless they hold.
    if (!WiFi.mode(WIFI_STA) || !radio_guard::holds()) {
        WiFi.mode(WIFI_OFF);
        return;
    }
#ifdef BRAIN_ZERO_BLE
    // IDF 4.4 requires modem sleep for the shared Wi-Fi/BLE radio. Keep the
    // Arduino cached mode consistent so driver recovery cannot disable it.
#ifdef BRAIN_ZERO_INSTALLER
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
#else
    WiFi.setSleep(battery_ble::radio_requires_sleep()?WIFI_PS_MIN_MODEM:WIFI_PS_NONE);
#endif
#else
    WiFi.setSleep(false);
#endif
    WiFi.setAutoReconnect(true);
#ifdef WIFI_LEGACY_BG
    const esp_err_t protocol_result = esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G);
#ifdef BRAIN_ZERO_BLE
    if (protocol_result != ESP_OK) debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: setting legacy protocol failed (%s)\n", esp_err_to_name(protocol_result));
#else
    if (protocol_result != ESP_OK) Serial0.printf("# wifi: setting legacy protocol failed (%s)\n", esp_err_to_name(protocol_result));
#endif
#endif
    const auto &join = network_trial.testing() ? candidate : network;
    WiFi.begin(join.ssid, join.password);
}

const char *unit_hostname() {
    static char name[24] = "";
    if (!name[0]) {
        String mac = WiFi.macAddress();
        mac.replace(":", "");
        mac.toLowerCase();
        if (mac.length() != 12 || mac == "000000000000") return HOSTNAME;
        snprintf(name, sizeof name, "%s-%s", HOSTNAME, mac.c_str() + 6);
    }
    return name;
}

void refresh_mdns(const IPAddress &ip, uint32_t now) {
    if ((discovery_up && ip == mdns_alias_ip && ip == unit_alias_ip) || now - mdns_at < MDNS_RETRY_MS) return;
    mdns_at = now;
    if (!mdns_up) {
        if (!MDNS.begin(HOSTNAME)) return;
        mdns_up = true;
        MDNS.addService("http", "tcp", 80);
    }

    const char *unit = unit_hostname();
    if (ip != unit_alias_ip && strcmp(unit, HOSTNAME)) {
        if (uint32_t(unit_alias_ip) && mdns_delegate_hostname_remove(unit) != ESP_OK) return;
        // Removing a delegated hostname also removes its services.
        discovery_up = false;
        unit_alias_ip = IPAddress();
        mdns_ip_addr_t address = {};
        address.addr.type = ESP_IPADDR_TYPE_V4;
        address.addr.u_addr.ip4.addr = uint32_t(ip);
        if (mdns_delegate_hostname_add(unit, &address) == ESP_OK) unit_alias_ip = ip;
    } else if (ip == unit_alias_ip && !discovery_up) {
        // Host registration is queued. Publish only after the mDNS task has installed it.
        if (!mdns_hostname_exists(unit)) {
            unit_alias_ip = IPAddress(); // retry a failed registration
        } else {
            // Older phones look for the "brain-zero" instance. HA identifies the controller
            // by the SRV target, which must survive conflicts over the shared default name.
            discovery_up = mdns_service_exists("_brain-zero", "_tcp", unit) ||
                mdns_service_add_for_host(HOSTNAME, "_brain-zero", "_tcp", unit, 80, nullptr, 0) == ESP_OK;
        }
    }
    if (ip == mdns_alias_ip) return;
    if (uint32_t(mdns_alias_ip)) {
        // Both operations run in order on the mDNS task. Remove the old address before adding the new one.
        if (mdns_delegate_hostname_remove(LEGACY_HOSTNAME) != ESP_OK) return;
        mdns_alias_ip = IPAddress();
    }
    mdns_ip_addr_t legacy = {};
    legacy.addr.type = ESP_IPADDR_TYPE_V4;
    legacy.addr.u_addr.ip4.addr = uint32_t(ip);
    if (mdns_delegate_hostname_add(LEGACY_HOSTNAME, &legacy) == ESP_OK) {
        mdns_alias_ip = ip;
    } else {
#ifdef BRAIN_ZERO_BLE
        debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: old hostname alias unavailable\r\n");
#else
        Serial0.println("# wifi: old hostname alias unavailable");
#endif
    }
}

void stop_http() {
    vc_console::stop();
    // ESP-IDF tracks station link changes itself. Keep mDNS alive because the
    // bundled SDK leaves a dangling delegated hostname list after mdns_free().
    if (uint32_t(served_ip)) server.stop();
    served_ip = IPAddress();
}

void pause_station(uint32_t now) {
    cycle = Cycle::DISCONNECTING;
    cycle_at = now;
    ++wifi_epoch;
    stop_http();
    wait_for_gateway = wifi_policy.confirmed();
    mqtt_link::station_lost();
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
}

void cycle_station(uint32_t now, const char *reason) {
    if (cycle != Cycle::IDLE) return;
    ++wifi_cycles;
    const bool full = wifi_policy.needs_radio_cycle();
    if (full) ++full_radio_cycles;
    last_recovery = reason;
    recovery_heap = ESP.getFreeHeap();
    recovery_largest = ESP.getMaxAllocHeap();
    wifi_policy.cycled(now);
#ifdef BRAIN_ZERO_BLE
    debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: rejoining (%s), cycles=%lu, last_disconnect=%u, ap=%s, channel=%d\n",
#else
    Serial0.printf("# wifi: rejoining (%s), cycles=%lu, last_disconnect=%u, ap=%s, channel=%d\n",
#endif
                   reason, (unsigned long)wifi_cycles, disconnect_reason.load(),
                   WiFi.BSSIDstr().c_str(), WiFi.channel());
    pause_station(now);
    if (!full) cycle = Cycle::REASSOCIATING;
}

// The SDK runs each one-packet ICMP check in its own task. The loop does not
// wait for replies, and a reply from a previous network epoch is ignored.
void probe_gateway_path(uint32_t now, uint32_t gateway, uint32_t epoch) {
    wifi_policy.observe_gateway(gateway);
    if (probe_pending) {
        const int result = probe_result.exchange(0);
        if (!result) return;
        probe_pending = false;
        if (probe_gateway == gateway && probe_epoch == epoch) {
            wifi_policy.probe(result > 0);
            if (result > 0) {
                wait_for_gateway = false;
                wifi_verified_gateway = gateway;
                wifi_gateway_cookie = WIFI_GATEWAY_VERIFIED;
            }
        }
    }
    const bool new_link = gateway != probe_gateway || epoch != probe_epoch;
    if (new_link && gateway_ping) {
        esp_ping_delete_session(gateway_ping);
        gateway_ping = nullptr;
    }
    if (!gateway || (!new_link && now - probe_at < wifi_recovery::PROBE_MS)) return;
    probe_at = now;
    probe_epoch = epoch;
    probe_gateway = gateway;
    if (!gateway_ping) {
        esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
        config.count = 1;
        config.data_size = 16;
        ip_addr_set_ip4_u32(&config.target_addr, gateway);
        esp_ping_callbacks_t callbacks = {};
        callbacks.on_ping_end = [](esp_ping_handle_t session, void *) {
            uint32_t replies = 0;
            esp_ping_get_profile(session, ESP_PING_PROF_REPLY, &replies, sizeof replies);
            probe_result.store(replies ? 1 : -1);
        };
        if (esp_ping_new_session(&config, &callbacks, &gateway_ping) != ESP_OK) {
            wifi_policy.probe(false);
            return;
        }
    }
    probe_pending = esp_ping_start(gateway_ping) == ESP_OK;
    if (!probe_pending) wifi_policy.probe(false);
}

// Appends to a fixed buffer, keeping it terminated.
struct Out {
    char *p;
    size_t cap, n = 0;
    bool cut = false;  // something did not fit
    Out(char *buf, size_t size) : p(buf), cap(size) { p[0] = 0; }
    void add(const char *fmt, ...) {
        if (n + 1 >= cap) {
            cut = true;
            return;
        }
        va_list a;
        va_start(a, fmt);
        int k = vsnprintf(p + n, cap - n, fmt, a);
        va_end(a);
        if (k > 0 && (size_t)k >= cap - n) cut = true;
        if (k > 0) n += (size_t)k < cap - n ? (size_t)k : cap - n - 1;
    }
    void str(const char *s) {  // a JSON string
        add("\"");
        for (; *s; s++) {
            if (*s == '"' || *s == '\\') {
                add("\\%c", *s);
            } else if ((unsigned char)*s >= 0x20) {
                add("%c", *s);
            }
        }
        add("\"");
    }
};

const char *tf(bool b) { return b ? "true" : "false"; }
#ifdef BRAIN_ZERO_BLE
void solar_overview(Out &o, const ess::Decision &decision) {
    const auto solar=smartsolar::summary();
    o.add(",\"solar\":{\"count\":%u,\"online\":%u,\"faults\":%u,\"scheduled\":%s",
          solar.count,solar.online,solar.faults,tf(solar.scheduled));
    auto value=[&](const char *key,int watts){
        o.add(",\"%s\":",key);
        if (watts<0) o.add("null"); else o.add("%d",watts);
    };
    value("power",solar.watts);
    value("yield_wh",solar.yield_ckwh<0?-1:solar.yield_ckwh*10);
    value("hold_limit_w",solar.scheduled?decision.solar_hold_w:-1);
    value("shadow_charge_w",solar.dc_w>=0?decision.shadow_charge_w:-1);
    value("shadow_surplus_w",solar.dc_w>=0?decision.shadow_surplus_w:-1);
    o.add("}");
}
#endif

// What the ESS settings make this ESP32 do now.
void status_json(const EssView &v, Out &o) {
    const ess::Decision &d = v.decision;
    char voltage[16] = "null";
    if (v.voltage_valid) snprintf(voltage, sizeof voltage, "%.2f", v.voltage);
    char soc[16];
    if (v.soc_valid) {
        snprintf(soc, sizeof soc, "%.1f", v.soc);
    } else {
        snprintf(soc, sizeof soc, "null");
    }
    o.add("{\"run\":%s,\"ctl\":\"%s\",\"mode\":%d,\"mode_name\":\"%s\",\"state\":%u,\"state_name\":\"%s\",\"why\":\"%s\","
          "\"setpoint_w\":%d,\"target_w\":%d,\"flags\":%u,\"multi_flags\":%d,\"schedule\":%d,\"charging\":%s,"
          "\"capped\":%s,\"active_soc_limit\":%.1f,\"soc_limit\":%.1f,\"reached\":%u,\"soc\":%s,\"clock\":\"%s\","
          "\"clock_valid\":%s,\"battery_voltage\":%s,\"voltage_hold\":%s,\"voltage_hold_confirmed\":%s,"
          "\"charge_inhibited\":%s,\"grid_hold\":%s,\"detect_time_zone\":%s,\"time_zone\":",
          tf(v.settings.enabled), v.ctl, (int)v.settings.mode, ess::mode_name(v.settings.mode), d.state,
          ess::state_name(d.state), d.why, d.setpoint_w, d.target_w, d.flags, v.multi_flags, d.schedule, tf(d.charging),
          tf(d.capped), d.active_soc_limit, v.memory.soc_limit, v.memory.flags, soc, v.clock, tf(v.clock_valid),
          voltage, tf(d.voltage_hold), tf(v.voltage_hold_confirmed), tf(d.charge_inhibited), tf(d.grid_hold),
          tf(v.detect_time_zone));
    o.str(v.time_zone);
    o.add(",\"ess_layout\":"); o.str(v.inverter.ess_layout); o.add("}");
}

// The settings, named as the form fields.
void settings_json(const ess::Settings &s, Out &o) {
    o.add("{\"grid_ct\":%d,\"block_grid_charge\":%d,", s.grid_ct, s.block_grid_charge);
    o.add("\"run\":%d,\"mode\":%d,\"min_soc\":%.1f,\"grid_setpoint\":%d,\"max_charge\":%d,\"max_discharge\":%d,"
          "\"max_feed_in\":%d,\"max_import\":%d,\"always_peak_shave\":%d,\"dc_pv_feed_in\":0,\"ext_no_charge\":%d,"
#ifdef BRAIN_ZERO_BLE
          "\"ext_no_feed_in\":%d,\"safety_max\":%d,\"converter_cap\":%d,\"charge_input_da\":%d,\"voltage_hold_cv\":%u,\"voltage_release_cv\":%u,\"tz\":\"%s\","
          "\"schedules\":[",
#else
          "\"ext_no_feed_in\":%d,\"safety_max\":%d,\"converter_cap\":%d,\"charge_input_da\":%d,\"voltage_hold_cv\":%u,\"tz\":\"%s\",\"schedules\":[",
#endif
          s.enabled, (int)s.mode, s.min_soc, s.grid_setpoint_w, s.max_charge_w, s.max_discharge_w, s.max_feed_in_w,
          s.max_import_w, s.always_peak_shave, s.ext_no_charge, s.ext_no_feed_in, s.safety_max_w,
          s.converter_cap, s.charge_input_da,
#ifdef BRAIN_ZERO_BLE
          unsigned(s.voltage_hold_cv), unsigned(s.voltage_release_cv), s.tz);
#else
          unsigned(s.voltage_hold_cv), s.tz);
#endif
    for (int i = 0; i < ess::SCHEDULES; i++) {
        const ess::Schedule &w = s.schedule[i];
        o.add("%s{\"on\":%d,\"day\":%u,\"start\":%ld,\"duration\":%ld,\"soc\":%u,\"discharge\":%d}", i ? "," : "",
              w.enabled, w.day, (long)w.start_s, (long)w.duration_s, w.soc, w.allow_discharge);
    }
    // Keep the original six-field rows for existing Home Assistant clients.
    o.add("],\"schedule_grid_after_target\":[");
    for (int i = 0; i < ess::SCHEDULES; i++) o.add("%s%d", i ? "," : "", s.grid_after_target(i));
    o.add("]}");
}

// ---------------------------------------------------------------- reading the form

// Form fields into settings; a field left out keeps its value. The first bad one is named in `bad`.
// HTTP form requests and MQTT commands share the validation and readback handlers.
// The web handlers and MQTT dispatcher run sequentially on the Arduino loop task.
// Responses use one buffer, including the binary VEConfigure transfer.
constexpr size_t CONTROL_BODY_BYTES = rvsc::MAX_SIZE, MQTT_HEADER_BYTES = 32;
alignas(vebus::Requester::SettingsRead) unsigned char control_storage[MQTT_HEADER_BYTES + CONTROL_BODY_BYTES + 2];
char *const control_response = reinterpret_cast<char *>(control_storage);
char *const control_body = control_response + MQTT_HEADER_BYTES;
char json_fragment[2048];

class ControlExchange {
  public:
    explicit ControlExchange(WebServer &http) : http_(&http) {}
    ControlExchange(const cJSON *fields, char *reply, size_t capacity, restart_trigger::Cause source=restart_trigger::Cause::MQTT)
        : fields_(fields), reply_(reply), capacity_(capacity), source_(source) {}

    bool is_http() const { return http_ != nullptr; }
    void error(int code,const char *message) {
        char json[240];Out o(json,sizeof json);o.add("{\"ok\":false,\"error\":");o.str(message);o.add("}");
        sendHeader("Cache-Control","no-store");send(code,"application/json",json);
    }
    void ok(){sendHeader("Cache-Control","no-store");send(200,"application/json","{\"ok\":true}");}
    int status = 500;
    restart_trigger::Cause restart_source() const {
        if (!http_) return source_;
        const auto auth = console_auth::access(http_->header("Cookie"), http_->header("Authorization"), millis());
        return auth == console_auth::Access::API ? restart_trigger::Cause::API : restart_trigger::Cause::CONSOLE;
    }
    int args() const { return http_ ? http_->args() : cJSON_GetArraySize(fields_); }
    bool hasArg(const char *key) const {
        return http_ ? http_->hasArg(key) : cJSON_GetObjectItemCaseSensitive(fields_, key) != nullptr;
    }
    String arg(const char *key) const {
        return http_ ? http_->arg(key) : value(cJSON_GetObjectItemCaseSensitive(fields_, key));
    }
    String arg(int index) const { return http_ ? http_->arg(index) : value(cJSON_GetArrayItem(fields_, index)); }
    String argName(int index) const {
        if (http_) return http_->argName(index);
        const auto *field = cJSON_GetArrayItem(fields_, index);
        return field && field->string ? String(field->string) : String();
    }
    void sendHeader(const char *key, const char *value) {
        if (http_) http_->sendHeader(key, value);
    }
    void send(int code, const char *content_type, const char *body) {
        status = code;
        if (http_) {
            if (body == control_body) http_->send_P(code, content_type, body);
            else http_->send(code, content_type, body);
        } else if (body == reply_) {
            return;
        } else if (strlen(body) < capacity_) {
            memcpy(reply_, body, strlen(body) + 1);
        } else {
            status = 500;
            snprintf(reply_, capacity_, "{\"error\":\"Controller response exceeded the size limit\"}");
        }
    }

  private:
    static String value(const cJSON *item) {
        return cJSON_IsString(item) ? String(item->valuestring) : String();
    }
    WebServer *http_ = nullptr;
    const cJSON *fields_ = nullptr;
    char *reply_ = nullptr;
    size_t capacity_ = 0;
    restart_trigger::Cause source_=restart_trigger::Cause::CONSOLE;
};

class Fields {
    ControlExchange &input;
  public:
    explicit Fields(ControlExchange &request) : input(request) {}
    char bad[48] = "";
    bool get_long(const char *name, long *v, long lo, long hi) {
        if (!input.hasArg(name)) return false;
        String a = input.arg(name);
        char *end = nullptr;
        long x = strtol(a.c_str(), &end, 10);
        if (a.length() == 0 || *end != 0 || x < lo || x > hi) return fail(name);
        *v = x;
        return true;
    }
    void get(const char *name, int *v, long lo, long hi) {
        long x;
        if (get_long(name, &x, lo, hi)) *v = (int)x;
    }
    void get(const char *name, bool *v) {
        long x;
        if (get_long(name, &x, 0, 1)) *v = x != 0;
    }
    // Text, trimmed; whether it fits is the caller's check (ha::validate and the like).
    void get_text(const char *name, char *dst, size_t cap) {
        if (!input.hasArg(name)) return;
        String a = input.arg(name);
        a.trim();
        if (a.length() >= cap) {
            fail(name);
            return;
        }
        snprintf(dst, cap, "%s", a.c_str());
    }
    void get(const char *name, float *v, float lo, float hi) {
        if (!input.hasArg(name)) return;
        String a = input.arg(name);
        char *end = nullptr;
        float x = strtof(a.c_str(), &end);
        if (a.length() == 0 || *end != 0 || !(x >= lo && x <= hi)) {
            fail(name);
            return;
        }
        *v = x;
    }
    // "h:mm", "h:mm:ss" or seconds
    void get_time(const char *name, int32_t *v, long hi) {
        if (!input.hasArg(name)) return;
        String a = input.arg(name);
        const char *t = a.c_str();
        long h = -1, m = 0, sec = 0, secs = -1;
        char more;
        if (sscanf(t, "%ld:%ld:%ld%c", &h, &m, &sec, &more) == 3 || sscanf(t, "%ld:%ld%c", &h, &m, &more) == 2) {
            if (h >= 0 && m >= 0 && m <= 59 && sec >= 0 && sec <= 59) secs = h * 3600 + m * 60 + sec;
        } else if (sscanf(t, "%ld%c", &h, &more) == 1) {
            secs = h;
        }
        if (secs < 0 || secs > hi) {
            fail(name);
            return;
        }
        *v = (int32_t)secs;
    }

  private:
    bool fail(const char *name) {
        if (!bad[0]) snprintf(bad, sizeof bad, "%s", name);
        return false;
    }
};

bool settings_from_form(ControlExchange &input, ess::Settings &s, char *why, size_t cap) {
    Fields f(input);
    f.get("run", &s.enabled);
    f.get("grid_ct", &s.grid_ct);
    f.get("block_grid_charge", &s.block_grid_charge);
    if (input.hasArg("stop")) s.enabled = false;
    long mode;
    if (f.get_long("mode", &mode, 0, 3)) s.mode = (ess::Mode)mode;
    f.get("min_soc", &s.min_soc, 0, 100);
    f.get("grid_setpoint", &s.grid_setpoint_w, -ess::HARD_MAX_W, ess::HARD_MAX_W);
    f.get("max_charge", &s.max_charge_w, -1, ess::HARD_MAX_W);
    f.get("max_discharge", &s.max_discharge_w, -1, ess::HARD_MAX_W);
    f.get("max_feed_in", &s.max_feed_in_w, -1, ess::HARD_MAX_W);
    f.get("max_import", &s.max_import_w, -1, ess::HARD_MAX_W);
    f.get("always_peak_shave", &s.always_peak_shave);
    bool dc_pv_feed_in = false;
    f.get("dc_pv_feed_in", &dc_pv_feed_in);
    if (dc_pv_feed_in) {
        snprintf(why, cap, "DC solar overvoltage feed-in requires an externally controlled solar charger");
        return false;
    }
    f.get("ext_no_charge", &s.ext_no_charge);
    f.get("ext_no_feed_in", &s.ext_no_feed_in);
    f.get("charge_input_da", &s.charge_input_da, -1, 1000);
    // Older clients can echo these retired fields when saving other settings.
    // Refuse changes instead of acknowledging an ineffective control.
    if ((input.hasArg("converter_cap") && input.arg("converter_cap") != "1") ||
        (input.hasArg("safety_max") && input.arg("safety_max") != String(ess::HARD_MAX_W))) {
        snprintf(why, cap, "Use the inverter, charger or grid limit instead of the old safety cap");
        return false;
    }
    long voltage_hold;
    if (f.get_long("voltage_hold_cv", &voltage_hold, 0, ess::MAX_HOLD_CV)) s.voltage_hold_cv = uint16_t(voltage_hold);
#ifdef BRAIN_ZERO_BLE
    long voltage_release;
    if (f.get_long("voltage_release_cv", &voltage_release, 0, ess::MAX_HOLD_CV))
        s.voltage_release_cv = uint16_t(voltage_release);
#endif
    if (input.hasArg("tz")) {
        String tz = input.arg("tz");
        tz.trim();
        if (tz.length() == 0 || tz.length() >= sizeof s.tz || tz.indexOf('"') >= 0 || tz.indexOf('\\') >= 0) {
            snprintf(f.bad, sizeof f.bad, "tz");
        } else {
            snprintf(s.tz, sizeof s.tz, "%s", tz.c_str());
        }
    }
    for (int i = 0; i < ess::SCHEDULES; i++) {
        ess::Schedule &w = s.schedule[i];
        char name[sizeof "s00_grid_after_target"];
        long day;
        snprintf(name, sizeof name, "s%d_on", i + 1);
        f.get(name, &w.enabled);
        snprintf(name, sizeof name, "s%d_day", i + 1);
        if (f.get_long(name, &day, 0, ess::DAY_MONTHLY)) w.day = (uint8_t)day;
        snprintf(name, sizeof name, "s%d_start", i + 1);
        f.get_time(name, &w.start_s, 86399);
        snprintf(name, sizeof name, "s%d_duration", i + 1);
        f.get_time(name, &w.duration_s, 86400);
        int soc = w.soc;
        snprintf(name, sizeof name, "s%d_soc", i + 1);
        f.get(name, &soc, 0, 100);
        w.soc = (uint8_t)soc;
        snprintf(name, sizeof name, "s%d_discharge", i + 1);
        f.get(name, &w.allow_discharge);
        bool grid = s.grid_after_target(i);
        snprintf(name, sizeof name, "s%d_grid_after_target", i + 1);
        f.get(name, &grid);
        s.grid_after_target(i, grid);
    }
    if (f.bad[0]) {
        snprintf(why, cap, "bad value for %s", f.bad);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- handlers

void handle_root() {
    server.sendHeader("X-Frame-Options", "DENY");
    server.sendHeader("Cache-Control", "no-store");
#ifdef CONSOLE_HAS_GZIP
    server.sendHeader("Vary", "Accept-Encoding");
    String enc = server.header("Accept-Encoding");
    enc.toLowerCase();
    // Browser defaults advertise gzip without parameters. Other clients can use identity.
    for (unsigned start = 0; start < enc.length();) {
        int comma = enc.indexOf(',', start);
        unsigned end = comma < 0 ? enc.length() : unsigned(comma);
        String coding = enc.substring(start, end);
        coding.trim();
        if (coding == "gzip") {
            server.sendHeader("Content-Encoding", "gzip");
            server.send_P(200, "text/html", reinterpret_cast<const char *>(CONSOLE_GZIP), sizeof(CONSOLE_GZIP));
            return;
        }
        start = end + 1;
    }
#endif
    server.send_P(200, "text/html", CONSOLE_HTML);
}



bool decimal_u32(const char *s, uint32_t &v) {
    if (!s || !*s) return false;
    uint32_t n = 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9' || n > (UINT32_MAX - (*s - '0')) / 10) return false;
        n = n * 10 + (*s - '0');
    }
    v = n;
    return true;
}


void handle_inverter_get(ControlExchange &io) {
    listener_ess(view);
    size_t n = inverter::to_json(view.inverter, control_body, CONTROL_BODY_BYTES);
    if (!n || control_body[n - 1] != '}') {
        io.send(500, "application/json", "{\"error\":\"Inverter status overflow\"}");
        return;
    }
    Out o(control_body + n - 1, CONTROL_BODY_BYTES - n + 1);
    listener_ac_input_json(json_fragment, sizeof json_fragment);
    o.add(",\"ac_input\":%s", json_fragment);
    listener_pv_json(json_fragment, sizeof json_fragment);
    o.add(",\"pv_disable\":%s}", json_fragment);
    io.sendHeader("Cache-Control", "no-store");
    io.send(o.cut ? 500 : 200, "application/json", o.cut ? "{\"error\":\"Inverter status overflow\"}" : control_body);
}

void handle_ac_input_get() {
    listener_ac_input_json(control_body, CONTROL_BODY_BYTES);
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "application/json", control_body);
}
bool ac_number(ControlExchange &io, const char *key,float &v){
    String s=io.arg(key);if(!s.length())return false;char *end=nullptr;v=strtof(s.c_str(),&end);return end&&!*end&&isfinite(v);
}
void handle_ac_input_post(ControlExchange &io, bool settings){
    char why[180]="Send only the supported AC-input fields",json[256];uint32_t base=0,value=0;
    bool ok=io.hasArg("base")&&decimal_u32(io.arg("base").c_str(),base);
    if(settings){acinput::Config c;uint32_t minutes=0;
        ok=ok&&io.args()==4&&io.hasArg("reconnect_soc")&&io.hasArg("reconnect_v")&&io.hasArg("minutes")&&
            ac_number(io, "reconnect_soc",c.reconnect_soc)&&ac_number(io, "reconnect_v",c.reconnect_v)&&
            decimal_u32(io.arg("minutes").c_str(),minutes)&&minutes>=1&&minutes<=240;
        if(ok){c.minutes=minutes;ok=listener_ac_input_config(c,base,why,sizeof why);}
    }else{ok=ok&&io.args()==2&&io.hasArg("ignore")&&decimal_u32(io.arg("ignore").c_str(),value)&&value<=1;
        if(ok)ok=listener_ac_input_request(value,base,why,sizeof why);}
    Out o(json,sizeof json);o.add("{\"ok\":%s,\"%s\":",tf(ok),ok?"message":"error");o.str(ok&&settings?"Protection settings saved":why);o.add("}");
    io.send(ok?202:409,"application/json",json);
}
void handle_pv_get() {
    listener_pv_json(control_body, CONTROL_BODY_BYTES);
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "application/json", control_body);
}
void handle_pv_post(ControlExchange &io, bool settings){
    char why[160]="Send only base and the supported PV control field",json[256];uint32_t base=0,value=0;
    const char *key=settings?"seconds":"disable";
    bool ok=io.args()==2 && io.hasArg("base") && io.hasArg(key) &&
        decimal_u32(io.arg("base").c_str(),base) && decimal_u32(io.arg(key).c_str(),value);
    if(ok && settings){pvdisable::Config c;ok=value>=10 && value<=300;if(ok){c.seconds=value;ok=listener_pv_config(c,base,why,sizeof why);}}
    else if(ok){ok=value<=1;if(ok)ok=listener_pv_request(value,base,why,sizeof why);}
    Out o(json,sizeof json);o.add("{\"ok\":%s,\"%s\":",tf(ok),ok?"message":"error");o.str(ok?(settings?"Restoration duration saved":"Requested; wait for independent inverter flag readback"):why);o.add("}");
    io.send(ok?202:409,"application/json",json);
}

void handle_inverter_post(ControlExchange &io) {
    char why[160] = "Send exactly one inverter control", json[256];
    bool ok = io.args() == 1 && listener_inverter_command(io.argName(0).c_str(), io.arg(0).c_str(), why, sizeof why);
    Out o(json, sizeof json);
    o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Queued; confirmation will follow from the inverter" : why);
    o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}

void handle_charger_get(ControlExchange &io) {
    charger::View v;
    listener_charger(v);
    size_t n = charger::to_json(v, control_body, CONTROL_BODY_BYTES);
    io.sendHeader("Cache-Control", "no-store");
    io.send(n ? 200 : 500, "application/json", n ? control_body : "{\"error\":\"Charger status buffer is full\"}");
}

void handle_charger_post(ControlExchange &io) {
    char why[160] = "Send charge_current, absorption_voltage, float_voltage and base", json[256];
    charger::Change change;
    bool ok = io.args() == 4 && io.hasArg("base") && io.hasArg("charge_current") &&
              io.hasArg("absorption_voltage") && io.hasArg("float_voltage") &&
              charger::parse(io.arg("charge_current").c_str(), io.arg("absorption_voltage").c_str(),
                             io.arg("float_voltage").c_str(), io.arg("base").c_str(), change, why, sizeof why) &&
              listener_charger_set(change, why, sizeof why);
    Out o(json, sizeof json);
    o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Reading current settings before saving; wait for inverter readback" : why);
    o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}

void handle_charge_power(ControlExchange &io) {
    Fields fields(io);
    long watts = 0;
    int amps = -1;
    int64_t job = -1;
    char why[160] = "Invalid charging power", json[256];
    bool ok = io.args() == 1 && fields.get_long("watts", &watts, -1, ess::HARD_MAX_W) &&
              listener_charge_power(int(watts), amps, job, why, sizeof why);
    Out o(json, sizeof json);
    o.add("{\"ok\":%s,\"amps\":%d,\"job\":%lld,\"error\":", tf(ok), amps, static_cast<long long>(job));
    o.str(ok ? "" : why);
    o.add("}");
    io.send(ok ? (job < 0 ? 200 : 202) : 409, "application/json", json);
}

void handle_charger_read(ControlExchange &io) {
    char why[160] = "", json[256];
    bool ok = listener_charger_read(why, sizeof why);
    Out o(json, sizeof json);
    o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Reading charger settings from the inverter" : why);
    o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}

void handle_assist_get(ControlExchange &io) {
    charger::View v;
    listener_assist(v);
    size_t n = charger::to_json(v, control_body, CONTROL_BODY_BYTES);
    io.sendHeader("Cache-Control", "no-store");
    io.send(n ? 200 : 500, "application/json", n ? control_body : "{\"error\":\"Settings response overflow\"}");
}
void handle_assist_post(ControlExchange &io) {
    char why[160] = "Send power_assist, boost_factor and base", json[256];
    charger::Change change;
    bool ok = io.args() == 3 && io.hasArg("power_assist") && io.hasArg("boost_factor") && io.hasArg("base") &&
        charger::parse_assist(io.arg("power_assist").c_str(), io.arg("boost_factor").c_str(), io.arg("base").c_str(), change, why, sizeof why) &&
        listener_assist_set(change, why, sizeof why);
    Out o(json, sizeof json); o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Reading settings before saving; wait for inverter readback" : why); o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}
void handle_assist_read(ControlExchange &io) {
    char why[160] = "", json[256];
    bool ok = io.args() == 0 && listener_assist_read(why, sizeof why);
    Out o(json, sizeof json); o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Reading PowerAssist settings" : why); o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}

void handle_system_get(ControlExchange &io) {
    uint32_t boot_id; bool pending; const char *message;
    listener_system(boot_id, pending, message);
    String mac = WiFi.macAddress(); mac.replace(":", ""); mac.toLowerCase();
    char json[300]; Out o(json, sizeof json);
    o.add("{\"controller\":"); o.str(mac.c_str());
    o.add(",\"boot_id\":%u,\"restart_pending\":%s,\"uptime_s\":%.1f,\"message\":", boot_id, tf(pending), esp_timer_get_time() / 1e6);
    o.str(message); o.add("}");
    io.sendHeader("Cache-Control", "no-store"); io.send(200, "application/json", json);
}
void handle_system_post(ControlExchange &io) {
    char why[160] = "Send reboot=PRESS", json[256];
    bool ok = io.args() == 1 && io.hasArg("reboot") && io.arg("reboot") == "PRESS" && listener_restart(io.restart_source(), why, sizeof why);
    Out o(json, sizeof json); o.add("{\"ok\":%s,\"%s\":", tf(ok), ok ? "message" : "error");
    o.str(ok ? "Restart queued; wait for a different boot identifier" : why); o.add("}");
    io.send(ok ? 202 : 409, "application/json", json);
}

constexpr char OTA_TOKEN[] = "X-Brain-Zero-OTA", OTA_SIZE[] = "X-Firmware-Size";
constexpr char OTA_BUSY[] = "A GitHub firmware operation is already in progress.";
struct FirmwareUpload {
    bool seen = false, owns = false, complete = false;
    const char *error = nullptr;
} firmware_upload;

String request_host() {
    String host = server.hostHeader();
    if (host.endsWith(":80")) host.remove(host.length() - 3);
    return host;
}

// The console's name or address, asked for from this network.
bool firmware_host() {
    return local_network::private_ip(uint32_t(server.client().remoteIP())) && local_host(request_host());
}

void console_error(int code, const char *error) {
    char json[240];
    Out o(json, sizeof json);
    o.add("{\"ok\":false,\"error\":"); o.str(error); o.add("}");
    server.sendHeader("Cache-Control", "no-store");
    server.send(code, "application/json", json);
}
void console_ok() {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", "{\"ok\":true}");
}
void redirect(const char *path) {
    server.sendHeader("Location", path);
    server.sendHeader("Cache-Control", "no-store");
    server.send(303, "text/plain", "");
}
bool same_origin() {
    const String origin = server.header("Origin"), host = request_host();
    return server.header("Sec-Fetch-Site") != "cross-site" &&
        (!origin.length() || (local_host(host) && origin.equalsIgnoreCase("http://" + host)));
}
// To /setup or /login, and back to this page afterwards (after an update, to Keep on /firmware).
void redirect_for_access(const char *to) {
    String target(to);
    if (server.uri() != "/") target += String("?next=") + server.uri();
    redirect(target.c_str());
}
constexpr char SET_PASSWORD_FIRST[] = "Set a Remote Console password first.";
// The guard of every private route and upload. It must never allow a request while no password is
// set: EN 18031 gives no presumption of conformity if the user may do without one (EU 2025/138).
bool console_allowed(bool machine, bool report = true) {
    const bool api = server.uri().startsWith("/api/") || server.uri() == "/mcp";
    if (!firmware_host() || (server.method() != HTTP_GET && !same_origin())) {
        if (report) {
            security_log::soon(security_log::Event::ACCESS_REFUSED);
            console_error(403, "Open the controller using its local address.");
        }
        return false;
    }
    if (!console_auth::enabled()) {
        if (report) {
            if (api) console_error(401, SET_PASSWORD_FIRST);
            else redirect_for_access("/setup");
        }
        return false;
    }
    const auto access = console_auth::access(server.header("Cookie"), server.header("Authorization"), millis());
    if (access == console_auth::Access::SESSION || (machine && api && access == console_auth::Access::API)) return true;
    if (report) {
        if (server.header("Authorization").length()) security_log::soon(security_log::Event::ACCESS_REFUSED);
        if (api) console_error(401, "Sign in to the Remote Console.");
        else redirect_for_access("/login");
    }
    return false;
}
void private_route(const char *path, HTTPMethod method, WebServer::THandlerFunction handler,
                   WebServer::THandlerFunction upload = {}) {
    const bool machine = strncmp(path, "/api/device", 11) && strncmp(path, "/api/firmware", 13) &&
                         strncmp(path, "/api/upload", 11);
    auto main = [handler, machine] { if (console_allowed(machine)) handler(); };
    if (upload) server.on(path, method, main, [upload, machine] { if (console_allowed(machine, false)) upload(); });
    else server.on(path, method, main);
}
void handle_login() {
    if (!firmware_host() || !same_origin()) { console_error(403, "Open the controller using its local address."); return; }
    if (!console_auth::enabled()) { console_error(409, SET_PASSWORD_FIRST); return; }
    const uint32_t now = millis();
    if (console_auth::throttled(now)) {
        security_log::soon(security_log::Event::ACCESS_REFUSED);
        console_error(429, "Try again shortly."); return;
    }
    if (!console_auth::check_password(server.arg("password"), now)) {
        security_log::add(security_log::Event::SIGN_IN_FAILED);
        console_error(401, "Incorrect password"); return;
    }
    String session, device;
    const bool remember = server.arg("remember") == "1";
    if (!console_auth::browser_login(server.header("Cookie"), millis(), remember, session, device)) {
        console_error(503, remember ? "Could not remember this device. Check the clock or untick the box."
                                    : "Could not forget this device. Change the console password.");
        return;
    }
    security_log::add(security_log::Event::SIGNED_IN);
    if (device.length()) server.sendHeader("Set-Cookie", device);
    server.sendHeader("Set-Cookie", session);
    console_ok();
}
void handle_logout() {
    if (!firmware_host() || !same_origin()) { console_error(403, "Open the controller using its local address."); return; }
    const String cookie = server.header("Cookie");
    const bool signed_in = console_auth::access(cookie, "", millis()) == console_auth::Access::SESSION;
    const bool forgotten = console_auth::sign_out(cookie, millis());
    server.sendHeader("Set-Cookie", console_auth::FORGET);
    server.sendHeader("Set-Cookie", "bz_session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    if (!forgotten) { console_error(503, "Could not forget this device. Change the console password."); return; }
    if (signed_in) security_log::add(security_log::Event::SIGNED_OUT);
    console_ok();
}
// Only allow a local console path. Never reflect an arbitrary URL into Location.
void redirect_after_login() {
    const String next = server.arg("next");
    const char *path = next.c_str();
    const bool local = next.length() > 1 && next.length() < 64 && path[0] == '/' &&
        path[1] >= 'a' && path[1] <= 'z' && next != "/login" &&
        strspn(path, "/abcdefghijklmnopqrstuvwxyz-") == next.length();
    redirect(local ? path : "/");
}
bool admin_password(ControlExchange &io) {
    if ((io.is_http() && !firmware_host())) { io.error(403, "Open the controller using its local address."); return false; }
    if (console_auth::throttled(millis())) { io.error(429, "Try again shortly."); return false; }
    if (console_auth::check_password(io.arg("current"), millis())) return true;
    security_log::add(security_log::Event::SIGN_IN_FAILED);
    io.error(403, "Incorrect password");
    return false;
}
void save_console_password(ControlExchange &io, security_log::Event event) {
    const String password = io.arg("password");
    if (password.length() < 12 || password.length() > 64 || strlen(password.c_str()) != password.length()) {
        io.error(400, "Use a password of 12–64 bytes."); return;
    }
    if (!console_auth::set_password(password)) { io.error(500, "Could not save settings."); return; }
    security_log::add(event);
    if(io.is_http()) io.sendHeader("Set-Cookie", console_auth::sign_in(millis()).c_str());
    io.ok();
}
// The only write that works without a password, and only until the first one is stored.
void handle_setup() {
    if (!firmware_host() || !same_origin()) { console_error(403, "Open the controller using its local address."); return; }
    if (setup_ap && server.client().localIP() != WiFi.softAPIP()) {
        console_error(403, "Join this controller's setup Wi-Fi first."); return;
    }
    if (console_auth::enabled()) { console_error(409, "Sign in to the Remote Console."); return; }
    ControlExchange io(server);save_console_password(io,security_log::Event::PASSWORD_SET);
}
// A password can be changed, never removed. Only web::reset_password(), on the serial console, clears it.
void handle_console_password(ControlExchange &io) {
    if (!admin_password(io)) return;
    save_console_password(io,security_log::Event::PASSWORD_CHANGED);
}
// DLM-1. It needs the password and an explicit confirmation, and completes after any interruption.
void handle_erase(ControlExchange &io) {
    if (!admin_password(io)) return;
    if (io.arg("confirm") != "ERASE") { io.error(400, "Send confirm=ERASE"); return; }
    if (firmware_ota::status().trial) {
        // the older image that a restart would bring back could not finish the erase
        io.error(409, "Keep or roll back the current trial before uploading another build."); return;
    }
    char why[120];
    if (!listener_restart(restart_trigger::Cause::FACTORY_ERASE, why, sizeof why)) { io.error(409, why); return; }
    if (!factory_data::request_erase()) { listener_cancel_manual_restart(); io.error(500, "Could not save settings."); return; }
    io.sendHeader("Set-Cookie", "bz_session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    io.ok();
}
void handle_security_log() {
    security_log::text(control_body, CONTROL_BODY_BYTES);
    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("X-Content-Type-Options", "nosniff");
    server.send_P(200, "text/plain; charset=utf-8", control_body);
}
void handle_console_token(ControlExchange &io) {
    if (!admin_password(io)) return;
    char token[65];
    if (!console_auth::rotate_token(token)) { io.error(500, "Could not save settings."); return; }
    security_log::add(security_log::Event::TOKEN_CREATED);
    char json[100];
    snprintf(json, sizeof json, "{\"ok\":true,\"token\":\"%s\"}", token);
    io.sendHeader("Cache-Control", "no-store");
    io.send(200, "application/json", json);
}
bool wifi_confirmable() {
    return network_trial.testing() && network_trial.seconds(millis()) && cycle == Cycle::IDLE &&
           WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) && WiFi.SSID() == candidate.ssid;
}
bool on_home_interface() {
    if (!setup_ap) return true;
    const uint32_t peer = uint32_t(server.client().remoteIP());
    const uint32_t station_mask = uint32_t(WiFi.subnetMask());
    const uint32_t ap_mask = uint32_t(IPAddress(255,255,255,0));
    return server.client().localIP() == WiFi.localIP() && station_mask &&
           (peer & station_mask) == (uint32_t(WiFi.localIP()) & station_mask) &&
           (peer & ap_mask) != (uint32_t(WiFi.softAPIP()) & ap_mask);
}
void handle_device(ControlExchange &io) {
    char json[848];
    Out o(json, sizeof json);
    const bool connected = WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP());
    o.add("{\"ok\":true,\"language\":"); o.str(language.c_str());
    bool manual;
    const char *zone = listener_time_zone(manual);
    o.add(",\"time_zone_mode\":\"%s\",\"time_zone\":", manual ? "manual" : "auto"); o.str(zone);
    o.add(",\"password_enabled\":%s,\"token_set\":%s,\"wifi\":{\"connected\":%s,\"ssid\":",
          tf(console_auth::enabled()), tf(console_auth::has_token()), tf(connected));
    o.str(connected ? WiFi.SSID().c_str() : network.ssid);
    o.add(",\"ip\":"); o.str(connected ? WiFi.localIP().toString().c_str() : "");
    o.add(",\"host\":"); o.str(connected && unit_alias_ip == WiFi.localIP() ? unit_hostname() : "");
    o.add(",\"rssi\":%d,\"testing\":%s,\"confirmable\":%s,\"seconds\":%u,\"notice\":",
          connected ? int(WiFi.RSSI()) : 0, tf(network_trial.pending()), tf(wifi_confirmable()),
          unsigned(network_trial.seconds(millis())));
    o.str(network_notice);
    o.add(",\"can_save\":%s,\"can_forget\":%s},\"setup_mode\":%s,\"setup_ssid\":",
          tf(wifi_confirmable() && (!io.is_http() || on_home_interface())), tf(setup_network.ssid[0] && ui_prefs.isKey("wifi")), tf(setup_ap));
    o.str(setup_network.ssid);
    const uint32_t ap_mask = uint32_t(IPAddress(255,255,255,0));
    const bool via_setup = io.is_http() && setup_ap && (uint32_t(server.client().remoteIP()) & ap_mask) ==
        (uint32_t(WiFi.softAPIP()) & ap_mask);
    o.add(",\"victronconnect\":%s,\"via_setup\":%s}", tf(vc_console::enabled), tf(via_setup));
    io.sendHeader("Cache-Control", "no-store");
    io.send(200, "application/json", json);
}
void handle_network_test(ControlExchange &io) {
    if ((io.is_http() && !firmware_host())) { io.error(403, "Open the controller using its local address."); return; }
    if (network_trial.pending() || cycle != Cycle::IDLE || restart_shutdown || wifi_forget_pending) {
        io.error(409, "A connection test is already in progress."); return;
    }
    const String ssid = io.arg("ssid");
    String password = io.arg("password");
    if (!password.length() && ssid == network.ssid) password = network.password;
    device_settings::Network next;
    if (!ssid.length() || ssid.length() > 32 || password.length() > 64 ||
        strlen(ssid.c_str()) != ssid.length() || strlen(password.c_str()) != password.length()) {
        io.error(400, "Enter a valid Wi-Fi network and password."); return;
    }
    memcpy(next.ssid, ssid.c_str(), ssid.length());
    memcpy(next.password, password.c_str(), password.length());
    if (!device_settings::valid(next)) { io.error(400, "Enter a valid Wi-Fi network and password."); return; }
    if (!setup_ap && !strcmp(next.ssid, network.ssid) && !strcmp(next.password, network.password)) {
        network_notice = "Already using this network.";
        io.ok();
        return;
    }
    candidate = next;
    network_notice = "";
    network_trial.schedule(millis());
    io.ok();
}
void handle_network_keep(ControlExchange &io) {
    if ((io.is_http() && !firmware_host()) || !wifi_confirmable()) { io.error(409, "Connect to the new network before keeping it."); return; }
    if (io.is_http() && !on_home_interface()) {
        io.error(409, "Reconnect your phone to the home Wi-Fi before keeping it."); return;
    }
    if (ui_prefs.putBytes("wifi", &candidate, sizeof candidate) != sizeof candidate) {
        io.error(500, "Could not save settings."); return;
    }
    network = candidate;
    candidate = {};
    network_trial.confirm();
#ifdef BRAIN_ZERO_INSTALLER
    // The enrolled phone just confirmed a working station. The saved WLAN
    // also enables the ordinary Dashboard on subsequent boots.
    if (!io.is_http() && installer_ble::selected()) {
        installer_with_station = true;
        setup_ap = false;
        WiFi.setAutoReconnect(true);
    }
#endif
    security_log::add(security_log::Event::WIFI_CHANGED);
    network_notice = "Wi-Fi settings saved.";
    if (io.is_http() && setup_ap) setup_close_at = millis() + 1500; // finish the HTTP reply before removing setup Wi-Fi
    io.ok();
}

void handle_onboarding_identity() {
    if (!setup_ap || !firmware_host() || server.client().localIP() != WiFi.softAPIP()) {
        console_error(404, "Setup Wi-Fi is not active."); return;
    }
    char json[240]; Out o(json, sizeof json);
    o.add("{\"product\":\"brain_zero\",\"setup_ssid\":"); o.str(setup_network.ssid);
#ifdef BRAIN_ZERO_INSTALLER
    o.add(",\"installer_ble\":%u", installer_ble::phone_slots_full()?0u:1u);
#endif
    o.add(",\"claimed\":%s}", tf(console_auth::enabled()));
    server.sendHeader("Cache-Control", "no-store"); server.send(200, "application/json", json);
}

void handle_network_forget(ControlExchange &io) {
    if (io.arg("confirm") != "FORGET") { io.error(400, "Awaiting confirmation"); return; }
    if (!setup_network.ssid[0]) { io.error(409, "Setup Wi-Fi is not active."); return; }
    if (network_trial.pending()) { io.error(409, "A connection test is already in progress."); return; }
    if (firmware_release_job::busy() || firmware_ota::status().trial) {
        io.error(409, "Finish the current firmware update first."); return;
    }
    char why[120];
    if (!listener_restart(restart_trigger::Cause::FORGET_WIFI, why, sizeof why)) { io.error(409, why); return; }
    if (ui_prefs.isKey("wifi") && !ui_prefs.remove("wifi")) { listener_cancel_manual_restart(); io.error(500, "Could not save settings."); return; }
    wifi_forget_pending = true;
    security_log::add(security_log::Event::WIFI_CHANGED);
    io.ok();
}
#ifdef BRAIN_ZERO_INSTALLER
// Older commissioned units have no printed factory record. Generate their
// setup key on the device only when the signed-in owner requests an invitation.
bool installer_network() {
    device_settings::Network n;
    if (!factory_data::setup_network(n)) {
        constexpr char key[] = "installer-ap";
        if (ui_prefs.isKey(key)) {
            if (ui_prefs.getBytesLength(key) != sizeof n ||
                ui_prefs.getBytes(key, &n, sizeof n) != sizeof n || !device_settings::valid(n)) return false;
        } else {
            uint8_t random[16];
            esp_fill_random(random, sizeof random);
            uint8_t mac[6];
            if (!WiFi.macAddress(mac)) return false;
            snprintf(n.ssid, sizeof n.ssid, "bz-%02x%02x%02x%02x%02x%02x",
                     mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
            for (size_t i = 0; i < sizeof random; ++i)
                snprintf(n.password + i*2, 3, "%02x", random[i]);
            vebus::erase_secret(random, sizeof random);
            if (ui_prefs.putBytes(key, &n, sizeof n) != sizeof n) return false;
        }
    }
    setup_network = n;
    vebus::erase_secret(&n, sizeof n);
    return true;
}
void invite_installer() {
    if (server.client().localIP() != WiFi.localIP() || !on_home_interface() ||
        WiFi.status() != WL_CONNECTED || restart_shutdown || network_trial.pending() ||
        firmware_maintenance::state().active() || firmware_release_job::busy() ||
        firmware_ota::status().trial || firmware_ota::status().staged) {
        console_error(409, "Open the controller on its normal Wi-Fi after setup or updates finish."); return;
    }
    if (!invite_until && !invite_at) {
        if (!installer_ble::can_invite()) {
            console_error(409, "Finish the active controller operation and try setup again."); return;
        }
        if (setup_ap || !installer_network() ||
            (!installer_with_station && !ui_prefs.putBool("ble-with-wifi", true))) {
            console_error(409, "Could not prepare setup Wi-Fi."); return;
        }
        wifi_only_invite = installer_ble::phone_slots_full();
        if (!wifi_only_invite && installer_ble::selected() && !installer_ble::add_phone()) {
            console_error(409, "Finish the active controller operation and try setup again."); return;
        }
        installer_with_station = true;
        invite_at = millis() + 750;
    }
    char json[240]; Out o(json, sizeof json);
    o.add("{\"ssid\":"); o.str(setup_network.ssid); o.add(",\"key\":"); o.str(setup_network.password); o.add("}");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
    vebus::erase_secret(json, sizeof json);
}
#endif
void handle_network_scan() {
    if (network_trial.pending()) { console_error(409, "Finish the connection test first."); return; }
    const int count = WiFi.scanComplete();
    if (count == WIFI_SCAN_RUNNING) { server.send(200, "application/json", "{\"scanning\":true}"); return; }
    if (count < 0) {
        WiFi.scanNetworks(true);
        server.send(200, "application/json", "{\"scanning\":true}"); return;
    }
    Out o(control_body, CONTROL_BODY_BYTES); o.add("{\"scanning\":false,\"networks\":[");
    unsigned added = 0;
    for (int i = 0; i < count && added < 12; ++i) {
        const String ssid = WiFi.SSID(i);
        if (!ssid.length()) continue;
        bool duplicate = false;
        for (int j = 0; j < i; ++j) if (WiFi.SSID(j) == ssid) duplicate = true;
        if (duplicate) continue;
        o.add("%s{\"ssid\":", added++ ? "," : ""); o.str(ssid.c_str());
        o.add(",\"rssi\":%d,\"secure\":%s}", WiFi.RSSI(i), tf(WiFi.encryptionType(i) != WIFI_AUTH_OPEN));
    }
    o.add("]}"); WiFi.scanDelete();
    server.sendHeader("Cache-Control", "no-store"); server.send(200, "application/json", control_body);
}
void handle_network_revert(ControlExchange &io) {
    if ((io.is_http() && !firmware_host()) || !network_trial.pending()) { io.error(409, "There is no connection test."); return; }
    network_trial.cancel(millis());
    io.ok();
}
void handle_language(ControlExchange &io) {
    const String next = io.arg("code");
    if (!ui_language(next.c_str())) { io.send(400, "application/json", "{\"error\":\"Choose a supported language.\"}"); return; }
    if (next != language && ui_prefs.putString("language", next) != next.length()) {
        io.send(500, "application/json", "{\"error\":\"Could not save settings.\"}"); return;
    }
    language = next;
    io.send(200, "application/json", "{\"ok\":true}");
}

void handle_time_zone(ControlExchange &io) {
    const String mode = io.arg("mode");
    const String id = io.arg("zone");
    const bool first_detection = !io.hasArg("mode");
    const bool manual = mode == "manual";
    const auto *zone = id.length() ? controller_time::find(id.c_str()) : nullptr;
    if ((!first_detection && !manual && mode != "auto") || ((first_detection || manual || id.length()) && !zone)) {
        io.send(400, "application/json", "{\"error\":\"Choose a supported time zone.\"}"); return;
    }
    if (!listener_time_zone_set(zone, manual, first_detection)) {
        io.send(500, "application/json", "{\"error\":\"Could not save settings.\"}"); return;
    }
    io.send(200, "application/json", "{\"ok\":true}");
}

const char *firmware_access() {
    if (!firmware_host()) return "Open the firmware page using the controller's local address.";
    if (!firmware_ota::authorized(server.header(OTA_TOKEN).c_str())) return "Reload the firmware page and try again.";
    return nullptr;
}

#ifdef BRAIN_ZERO_BLE
void maintenance_json(Out &o) {
    const auto m=firmware_maintenance::status(millis());
    o.add("{\"phase\":");o.str(m.phase);
    o.add(",\"pending\":%s,\"active\":%s,\"remaining_s\":%u,\"message\":",tf(m.pending),tf(m.active),unsigned(m.remaining_s));
    o.str(m.message);o.add("}");
}

#endif
void firmware_reply(int code, const char *why = nullptr, ControlExchange *model=nullptr) {
    ControlExchange http(server);auto &io=model?*model:http;
    char json[1024];
    Out o(json, sizeof json);
    o.add("{\"ok\":%s", tf(!why));
    if (why) {
        o.add(",\"error\":");
        o.str(why);
    } else {
        const auto s = firmware_release_job::ota_status();
        uint32_t boot_id;
        bool pending;
        const char *ignored;
        listener_system(boot_id, pending, ignored);
        o.add(",\"boot_id\":%u,\"build\":", unsigned(boot_id));
        o.str(diagnostics::BUILD);
        o.add(",\"slot\":"); o.str(s.slot);
        o.add(",\"target\":"); o.str(s.target);
        o.add(",\"offset\":%u,\"max_bytes\":%u,\"staged_bytes\":%u,\"safe\":%s,"
              "\"staged\":%s,\"trial\":%s,\"pending\":%s,\"release_busy\":%s,\"token\":",
              s.running_offset, unsigned(s.max_bytes), unsigned(s.staged_bytes),
              tf(listener_firmware_allowed()), tf(s.staged), tf(s.trial), tf(pending), tf(firmware_release_job::busy()));
        o.str(s.token);
        const char *unavailable = nullptr;
        const auto remaining = listener_update_mode(&unavailable);
        o.add(",\"update_mode_s\":%u,\"update_mode_reason\":", remaining);
        o.str(unavailable ? unavailable : "");
        o.add(",\"message\":"); o.str(s.message);
#ifdef BRAIN_ZERO_BLE
        o.add(",\"bluetooth_allocated\":%s,\"maintenance\":",tf(listener_firmware_bluetooth_allocated()));maintenance_json(o);
#endif
    }
    o.add("}");
    io.sendHeader("Cache-Control", "no-store");
    io.send(code, "application/json", json);
}

void firmware_release_reply(int code, const char *error = nullptr, ControlExchange *model=nullptr) {
    ControlExchange http(server);auto &io=model?*model:http;
    if (error) { io.error(code, error); return; }
    const auto s = firmware_release_job::status();
#ifdef BRAIN_ZERO_BLE
    char json[768];
#else
    char json[512];
#endif
    Out o(json, sizeof json);
    o.add("{\"ok\":true,\"status\":\"%s\",\"size\":%lu,\"received\":%u,\"preview\":%s,\"channel\":\"%s\",\"tag\":",
          s.phase, (unsigned long)s.build.size, unsigned(s.received), tf(s.build.preview),
          "public");
    o.str(s.build.tag);
    o.add(",\"can_stage\":%s,\"blocked_by\":", tf(s.can_stage)); o.str(s.blocked_by);
#ifdef BRAIN_ZERO_BLE
    o.add(",\"message\":"); o.str(s.message);
    o.add(",\"maintenance\":");maintenance_json(o);o.add("}");
#else
    o.add(",\"message\":"); o.str(s.message); o.add("}");
#endif
    io.sendHeader("Cache-Control", "no-store");
    io.send(code, "application/json", json);
}

void firmware_release_check() {
    const char *why = firmware_access();
    if (!why && firmware_release_job::busy()) why = OTA_BUSY;
    if (!why) {
        const auto s = firmware_ota::status();
        if (!s.max_bytes || s.trial || s.staged || s.queued != firmware_ota::Action::NONE)
            why = "Finish the current firmware update before checking GitHub.";
#ifdef BRAIN_ZERO_BLE
        else why = listener_firmware_release_check();
#else
        else why = firmware_release_job::check(diagnostics::RELEASE_VERSION, s.max_bytes);
#endif
    }
    firmware_release_reply(why ? 409 : 202, why);
}

void firmware_release_stage() {
    const char *why = firmware_access();
    if (!why && firmware_release_job::busy()) why = OTA_BUSY;
#ifdef BRAIN_ZERO_BLE
    if (!why) why = listener_firmware_release_stage(server.arg("tag").c_str());
#else
    if (!why) why = firmware_release_job::stage(server.arg("tag").c_str(),
                                               listener_firmware_download_begin, listener_firmware_download_end);
#endif
    firmware_release_reply(why ? 409 : 202, why);
}

#ifdef BRAIN_ZERO_BLE
void firmware_release_cancel() {
    const char *why=firmware_access();
    if(!why)why=listener_firmware_maintenance_cancel();
    firmware_release_reply(why?409:202,why);
}

#endif
size_t firmware_size() {
    const String size = server.header(OTA_SIZE);
    if (!size.length() || size.length() > 7) return 0;
    size_t bytes = 0;
    for (size_t i = 0; i < size.length(); ++i) {
        if (size[i] < '0' || size[i] > '9') return 0;
        bytes = bytes * 10 + (size[i] - '0');
    }
    return bytes;
}

void firmware_upload_chunk() {
    const HTTPUpload &up = server.upload();
    auto &request = firmware_upload;
    if (up.status == UPLOAD_FILE_START) {
        if (request.seen) {
            request.error = "Upload one application file at a time.";
            return;
        }
        request.seen = true;
        request.error = firmware_access();
        if (request.error) return;
        if (firmware_release_job::busy()) { request.error = OTA_BUSY; return; }
        if (!listener_firmware_allowed()) {
            request.error = "Connect mains and wait for inverter operations to finish.";
            return;
        }
        String filename = up.filename;
        filename.toLowerCase();
        if (up.name != "firmware" || !filename.endsWith(".bin")) {
            request.error = "Choose a firmware.bin application file.";
            return;
        }
        request.error = firmware_ota::start(firmware_size());
        request.owns = !request.error;
#ifdef BRAIN_ZERO_BLE
        if(request.owns)firmware_maintenance::state().activity(millis());
#endif
    } else if (up.status == UPLOAD_FILE_WRITE && request.owns && !request.error) {
        request.error = firmware_ota::write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        request.complete = true;
    }
}

void finish_firmware_upload() {
    auto &request = firmware_upload;
    const char *why = request.error;
    if (!why) why = request.owns && request.complete ? firmware_ota::finish() : "No complete application file received.";
#ifdef BRAIN_ZERO_BLE
    if (why && request.owns) {
        firmware_ota::discard(why);
        listener_firmware_maintenance_discarded();
    }
#else
    if (why && request.owns) firmware_ota::discard(why);
#endif
    request = {};
    firmware_reply(why ? 400 : 200, why);
}

#ifdef BRAIN_ZERO_MP2_BENCH
// A separate route keeps inverter images out of both ESP OTA slots. Consume
// one file as a stream; the callback has no access to the VE.Bus transmitter.
struct BenchImageCheck {
    mbedtls_sha256_context hash{};
    size_t received = 0;
    bool started = false, failed = false, matched = false;
    void reset() {
        mbedtls_sha256_free(&hash);
        mbedtls_sha256_init(&hash);
        received = 0;
        started = failed = matched = false;
    }
} bench_image;
mp2_bench::Store bench_store;

void check_mp2_image_chunk() {
    auto &job = bench_image;
    const auto &up = server.upload();
    if (!firmware_host() || !same_origin()) { job.failed = true; return; }
    if (up.status == UPLOAD_FILE_START) {
        if (job.started || job.failed) { job.failed = true; return; }
        job.started = true;
        job.failed = mbedtls_sha256_starts_ret(&job.hash, 0) != 0;
        if (server.uri().endsWith("/stage") && !job.failed)
            job.failed = strcmp(listener_mp2_bench_observation(), "source_confirmed") || !bench_store.begin();
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        job.reset();
    } else if (job.started && !job.failed && up.status == UPLOAD_FILE_WRITE) {
        job.failed = up.currentSize > mp2_bench::image_size - job.received ||
                     mbedtls_sha256_update_ret(&job.hash, up.buf, up.currentSize) != 0;
        if (server.uri().endsWith("/stage") && !job.failed)
            job.failed = !bench_store.append(job.received, up.buf, up.currentSize);
        if (!job.failed) job.received += up.currentSize;
    } else if (job.started && !job.failed && up.status == UPLOAD_FILE_END) {
        uint8_t digest[32];
        if (job.received != mp2_bench::image_size || mbedtls_sha256_finish_ret(&job.hash, digest) != 0) return;
        job.matched = mp2_bench::matches_image(job.received, digest);
    }
}
void finish_mp2_image_check() {
    const bool ok = bench_image.started && !bench_image.failed && bench_image.matched &&
                    (!server.uri().endsWith("/stage") || bench_store.verified());
    bench_image.reset();
    char result[155];
    snprintf(result, sizeof result, "{\"image_matches\":%s,\"observation\":\"%s\",\"programming_available\":false}",
             tf(ok), listener_mp2_bench_observation());
    server.sendHeader("Cache-Control", "no-store");
    server.send(ok ? 200 : 400, "application/json", result);
}
#endif

const char *maintenance_auth(ControlExchange &io) {
    if(io.is_http())return firmware_access();
    return firmware_ota::authorized(io.arg("proof").c_str())?nullptr:"Reload Firmware update and try again.";
}
void firmware_action(ControlExchange &io,firmware_ota::Action action) {
    const char *why = maintenance_auth(io);
    if (!why && firmware_release_job::busy()) why = OTA_BUSY;
    if (!why) why = listener_firmware_restart(action);
    if (!why) security_log::add(security_log::Event::UPDATE_STARTED);
    firmware_reply(why ? 409 : 202, why,&io);
}

void update_mode(ControlExchange &io) {
        if (const char *why = maintenance_auth(io)) { firmware_reply(403, why,&io); return; }
        const String enabled = io.arg("enabled");
        if (enabled != "0" && enabled != "1") { firmware_reply(400, "Choose On or Off.",&io); return; }
        const char *why = listener_set_update_mode(enabled == "1");
        firmware_reply(why ? 409 : 200, why,&io);
}
void keep_image(ControlExchange &io) {
        const char *why = maintenance_auth(io);
        if (!why && firmware_release_job::busy()) why = OTA_BUSY;
        if (!why) {
            why = firmware_ota::keep();
            if (!why) security_log::add(security_log::Event::UPDATE_KEPT);
        }
        firmware_reply(why ? 409 : 200, why,&io);
}
void discard_image(ControlExchange &io) {
        const char *why = maintenance_auth(io);
        if (!why && firmware_release_job::busy()) why = OTA_BUSY;
        if (!why) {
            const auto s = firmware_ota::status();
            if (!s.staged || s.queued != firmware_ota::Action::NONE) why = "No staged image can be discarded.";
            else {
                firmware_ota::discard("Staged image discarded. Current firmware will continue to run.");
                firmware_release_job::discarded();
#ifdef BRAIN_ZERO_BLE
                listener_firmware_maintenance_discarded();
#endif
            }
        }
        firmware_reply(why ? 409 : 200, why,&io);
}

void send_state(ControlExchange &io, bool diagnostic) {
    static vebus::State s;  // handlers run on the Arduino loop task only
    char *out = control_body;
    faults::Report report;
    listener_state(s, &report);
    const int64_t now = esp_timer_get_time();
    const bool overview = !diagnostic && io.hasArg("view") && io.arg("view") == "overview";
    const size_t n = vebus::to_json(s, now, nullptr, out, CONTROL_BODY_BYTES, overview);
    if (!n || n >= CONTROL_BODY_BYTES || out[n - 1] != '}') {
        io.send(500, "application/json", "{\"error\":\"Controller snapshot overflow\"}");
        return;
    }
    listener_ess(view);
    Out e(out + n - 1, CONTROL_BODY_BYTES - n + 1);
    e.add(",\"battery_soc_source\":");
    e.str(view.external_soc_label ? view.external_soc_label : "Inverter SOC");
    e.add(",\"battery_soc\":");
    if (view.external_soc_label) {
        if (view.external_soc_age_s >= 0) e.add("[%.2f,%.2f]", view.external_soc_value, view.external_soc_age_s);
        else e.add("null");
    } else if (s.soc.t != vebus::NEVER && now >= s.soc.t) {
        e.add("[%.2f,%.2f]", s.soc.v, (now - s.soc.t) / 1e6);
    } else {
        e.add("null");
    }
    if (overview) {
#ifdef BRAIN_ZERO_BLE
        solar_overview(e,view.decision);
#endif
        e.add(",\"ctl\":{\"state\":"); e.str(view.ctl);
        e.add(",\"ess_layout\":"); e.str(view.inverter.ess_layout);
        e.add("},\"ess\":{\"run\":%s,\"schedule\":%d,\"setpoint_w\":%d,\"mode_name\":",
              tf(view.settings.enabled), view.decision.schedule, view.decision.setpoint_w);
        e.str(ess::mode_name(view.settings.mode));
        e.add(",\"state_name\":"); e.str(ess::state_name(view.decision.state));
        e.add(",\"why\":"); e.str(view.decision.why);
        e.add("}");
    } else {
        listener_tx_json(json_fragment, sizeof json_fragment);
        e.add(",\"rssi\":%d,\"heap\":%u,\"ip\":\"%s\",%s", (int)WiFi.RSSI(),
              (unsigned)ESP.getFreeHeap(), WiFi.localIP().toString().c_str(), json_fragment);
        mqtt_link::status_json(json_fragment, sizeof json_fragment);
        e.add(",\"mqtt\":%s,\"ess\":", json_fragment);
        status_json(view, e);
        wifi_ap_record_t ap = {};
        const bool associated = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
        int8_t tx_power = 0;
        esp_wifi_get_max_tx_power(&tx_power);
        wifi_bandwidth_t width = WIFI_BW_HT20;
        const bool width_known = esp_wifi_get_bandwidth(WIFI_IF_STA, &width) == ESP_OK;
        e.add(",\"wifi_recovery\":{\"gateway_verified\":%s,\"gateway_misses\":%u,\"radio_cycles\":%u,"
              "\"disconnect_reason\":%u,\"disconnects\":%u,\"restart_used\":false,\"full_cycles\":%u,"
              "\"last_recovery\":\"%s\",\"recovery_heap\":%u,\"recovery_largest\":%u,"
              "\"bssid\":\"%s\",\"channel\":%u,\"ap_security\":%d,\"tx_power_qdbm\":%d,\"width_mhz\":%u,\"link_mhz\":%u}",
              tf(wifi_policy.confirmed()), wifi_policy.misses(), unsigned(wifi_cycles), disconnect_reason.load(),
              disconnect_count.load(), unsigned(full_radio_cycles), last_recovery, unsigned(recovery_heap), unsigned(recovery_largest),
              associated ? WiFi.BSSIDstr().c_str() : "", unsigned(ap.primary), associated ? int(ap.authmode) : -1,
              int(tx_power), width_known ? (width == WIFI_BW_HT20 ? 20u : 40u) : 0u, radio_guard::link_mhz());
        listener_ac_input_json(json_fragment, sizeof json_fragment);
        e.add(",\"ac_input\":%s", json_fragment);
        listener_pv_json(json_fragment, sizeof json_fragment);
        e.add(",\"pv_disable\":%s", json_fragment);
    }
    const float sustain_age = faults::age(report.extended_at, now);
    const bool sustain_known = report.firmware == faults::TESTED_FIRMWARE && report.valid_bits > 1 && sustain_age >= 0;
    // Native Venus mk2-dbus maps FF bit 1 to SustainMode. This is cached readback only.
    const auto &live = listener_warning_status();
    e.add(",\"warning_status\":{\"low_heat\":%u,\"led_code\":%d,\"leds_known\":%s,\"levels\":[%d,%d,%d,%d],"
          "\"mains_lost\":%s,\"sustain\":%s,\"sustain_age_s\":%.1f,\"history_revision\":%u,\"extra_levels\":[",
          unsigned(view.low_heat), live.led_code, tf(live.leds_known), live.levels[0], live.levels[1],
          live.levels[2], live.levels[3],
          live.mains_lost < 0 ? "null" : tf(live.mains_lost != 0),
          sustain_known ? tf(report.extended_flags & 2u) : "null", sustain_known ? sustain_age : -1.f,
          unsigned(listener_warning_history().revision));
    for (int kind = warnings::VOLTAGE_SENSE; kind < warnings::KIND_COUNT; ++kind)
        e.add("%s%d", kind == warnings::VOLTAGE_SENSE ? "" : ",", live.levels[kind]);
    e.add("]}");
    if (diagnostic) {
        static diagnostics::Cache cached;
        listener_diagnostics(cached);
        uint32_t boot;
        bool pending;
        const char *message;
        listener_system(boot, pending, message);
        int reset = int(esp_reset_reason());
        multi_heap_info_t heap = {};
        heap_caps_get_info(&heap, MALLOC_CAP_INTERNAL);
        e.add(",\"diagnostics\":{\"schema\":1,\"build\":\"%s\",\"boot_id\":%u,\"reset_code\":%d,\"reset_reason\":\"%s\",\"heap_total\":%u,\"heap_used\":%u,\"min_heap\":%u,\"max_alloc_heap\":%u,\"loop_stack_min_free\":%u,\"restart_pending\":%s",
              diagnostics::BUILD, boot, reset, diagnostics::reset_name(reset),
              unsigned(heap.total_free_bytes + heap.total_allocated_bytes), unsigned(heap.total_allocated_bytes),
              unsigned(heap.minimum_free_bytes), unsigned(heap.largest_free_block),
              unsigned(uxTaskGetStackHighWaterMark(nullptr)), tf(pending));
        e.add(",\"restart_trigger\":");
        if (const char *trigger = listener_last_restart_trigger()) e.str(trigger);
        else e.add("null");
        if (!diagnostics::to_json(cached, json_fragment, sizeof json_fragment)) e.cut = true;
        e.add(",\"cached\":%s", json_fragment);
        if (!charger::to_json(cached.charger, json_fragment, sizeof json_fragment)) e.cut = true;
        e.add(",\"charger\":%s", json_fragment);
        if (!faults::to_json(cached.faults, cached.now, cached.led_code, json_fragment, sizeof json_fragment)) e.cut = true;
        e.add(",\"faults\":%s}", json_fragment);
    }
    e.add("}");
    io.sendHeader("Cache-Control", "no-store");
    io.send(e.cut ? 500 : 200, "application/json", e.cut ? "{\"error\":\"Controller snapshot overflow\"}" : out);
}
void handle_state(ControlExchange &io) { send_state(io, false); }
void handle_diagnostics_get() { ControlExchange io(server); send_state(io, true); }
constexpr const char *WARNING_NAMES[] = {
    "low_battery", "overload", "temperature", "dc_ripple", "vebus_error", "mains_lost", "voltage_sense",
    "temperature_sense", "high_dc_voltage", "high_dc_current", "ac_not_accepted"
};
static_assert(sizeof WARNING_NAMES / sizeof WARNING_NAMES[0] == warnings::KIND_COUNT, "Update warning names");

void warning_history_json(Out &o, bool include_names = false) {
    const auto &history = listener_warning_history();
    o.add("{\"revision\":%u,", unsigned(history.revision));
    if (include_names) {
        o.add("\"kind_names\":[");
        for (unsigned i = 0; i < warnings::KIND_COUNT; ++i) {
            o.add("%s\"%s\"", i ? "," : "", WARNING_NAMES[i]);
        }
        o.add(R"(],"level_names":{"1":"warning","2":"alarm"},"timestamp_fields":["unix_s_or_zero","uptime_s"],)");
    }
    o.add("\"entries\":[");
    for (uint32_t i = history.data.count; i > 0; --i) {
        const auto &e = history.data.entries[i - 1];
        o.add("%s{\"kind\":%u,\"level\":%u,\"code\":%u,\"appeared\":[%u,%u],\"cleared\":",
              i == history.data.count ? "" : ",", unsigned(e.kind), unsigned(e.level), unsigned(e.code),
              unsigned(e.appeared.utc), unsigned(e.appeared.uptime_s));
        if (e.closed) o.add("[%u,%u]}", unsigned(e.cleared.utc), unsigned(e.cleared.uptime_s));
        else o.add("null}");
    }
    o.add("]}");
}

void handle_warning_history_get(ControlExchange &io) {
    Out o(control_body, CONTROL_BODY_BYTES);
    warning_history_json(o);
    io.sendHeader("Cache-Control", "no-store");
    io.send(o.cut ? 500 : 200, "application/json", o.cut ? "{\"error\":\"Warning history overflow\"}" : control_body);
}
void handle_fault_report_read() {
    if(server.args()!=0 && !(server.args()==1 && server.hasArg("plain") && server.arg("plain").isEmpty())){
        server.send(400,"application/json","{\"error\":\"This read accepts no parameters\"}");return;
    }
    char why[160]="",json[256];
    bool ok=listener_fault_report_read(why,sizeof why);
    Out o(json,sizeof json);o.add("{\"ok\":%s,\"%s\":",tf(ok),ok?"message":"error");
    o.str(ok?"Reading fault report; no settings or history will be changed":why);o.add("}");
    server.sendHeader("Cache-Control","no-store");server.send(ok?202:409,"application/json",json);
}

void ess_json(Out &o) {
    listener_ess(view);
    o.add("{\"inverter_access\":%u,\"settings\":", view.access);
    settings_json(view.settings, o);
    uint32_t ct_id;
    const char *ct_message;
    const char *ct_state = listener_ct_save(ct_id, ct_message);
    o.add(",\"ct_save\":{\"id\":%u,\"state\":\"%s\",\"message\":", unsigned(ct_id), ct_state);
    o.str(ct_message);
    o.add("}");
    const auto &l = view.limits;
    o.add(",\"limits\":{\"grid_w\":%d,\"discharge_w\":%d,\"charge_w\":%d,\"input_da\":%d,\"min_cv\":%d,\"max_cv\":%d,\"continuous_w\":%d,\"peak_s\":%d,\"warning_support_w\":%d,\"low_heat\":%u,\"heat_reset_ready\":%s}",
          l.grid_w,l.discharge_w,l.charge_w,l.input_da,l.min_cv,l.max_cv,l.continuous_w,
          l.discharge_w > l.continuous_w ? ess::GRID_PEAK_SECONDS : 0,view.warning_support_w,unsigned(view.low_heat),tf(view.heat_reset_ready));
    o.add(",\"status\":");
    status_json(view, o);
    o.add("}");
}

// GET /api/ess: {"settings":{...},"status":{...}}
void handle_ess_get(ControlExchange &io) {
    Out o(control_body, CONTROL_BODY_BYTES);
    ess_json(o);
    io.sendHeader("Cache-Control", "no-store");
    io.send(o.cut ? 500 : 200, "application/json", o.cut ? "{\"error\":\"ESS status overflow\"}" : control_body);
}

void mcp_power_json(Out &o) {
    vebus::State state;
    listener_state(state, nullptr);
    const int64_t now = esp_timer_get_time();
    const bool bus_fresh = state.bus_fresh(now);
    auto sample = [&](const char *key, const vebus::Reading &reading, float sign = 1.f,
                      int64_t freshness_us = 5000000) {
        o.add(",\"%s\":", key);
        if (bus_fresh && warnings::fresh(reading.t, now, freshness_us) && isfinite(reading.v)) {
            o.add("{\"value\":%.2f,\"age_s\":%.2f}", double(sign * reading.v), double(now - reading.t) / 1e6);
        } else {
            o.add("null");
        }
    };
    o.add("{\"uptime_s\":%.2f,\"vebus_fresh\":%s", double(now) / 1e6, tf(bus_fresh));
    sample("ac_input_w_import_positive", state.acin_w, -1);
    sample("ac_input_v", state.mains_v);
    sample("ac_input_a", state.mains_a);
    sample("ac_output_net_w", state.acout_w);
    sample("ac_output_v", state.inverter_v);
    sample("ac_frequency_hz", state.ac_hz);
    sample("battery_w_charge_positive", state.inverter_w);
    sample("battery_a_charge_positive", state.reported_battery_current());
    sample("battery_v", state.bat_v);
    sample("multiplus_soc_percent", state.soc, 1, 60000000);
    o.add("}");
}

bool mcp_diagnostics_json(Out &o) {
    diagnostics::Cache cached;
    listener_diagnostics(cached);
    char part[1800];
    const auto &live = listener_warning_status();
    o.add("{\"build\":\"%s\",\"uptime_s\":%.2f,\"wifi_rssi_dbm\":%d,\"wifi_disconnects\":%u,"
          "\"wifi_rejoins\":%u,\"gateway_verified\":%s,\"controller_state\":",
          diagnostics::BUILD, double(cached.now) / 1e6, int(WiFi.RSSI()), disconnect_count.load(),
          unsigned(wifi_cycles), tf(wifi_policy.confirmed()));
    listener_ess(view);
    o.str(view.ctl);
    o.add(",\"mains_lost\":%s,\"vebus_led_error\":", live.mains_lost < 0 ? "null" : tf(live.mains_lost));
    if (live.led_code > 0) o.add("%d", live.led_code); else o.add("null");
    o.add(",\"warnings\":{");
    for (unsigned i = 0; i < warnings::KIND_COUNT; ++i) {
        o.add("%s\"%s\":", i ? "," : "", WARNING_NAMES[i]);
        switch (live.levels[i]) {
        case warnings::CLEAR: o.str("clear"); break;
        case warnings::PREALARM: o.str("warning"); break;
        case warnings::ALARM: o.str("alarm"); break;
        default: o.add("null"); break;
        }
    }
    o.add("}");
    if (!diagnostics::to_json(cached, part, sizeof part)) return false;
    o.add(",\"cached\":%s", part);
    if (!faults::to_json(cached.faults, cached.now, cached.led_code, part, sizeof part)) return false;
    o.add(",\"fault_report\":%s", part);
    if (!charger::to_json(cached.charger, part, sizeof part)) return false;
    o.add(",\"charger\":%s}", part);
    return !o.cut;
}

bool mcp_snapshot(mcp::Tool tool, char *out, size_t size) {
    Out o(out, size);
    switch (tool) {
    case mcp::Tool::POWER_FLOW: mcp_power_json(o); break;
    case mcp::Tool::ESS: ess_json(o); break;
    case mcp::Tool::DIAGNOSTICS: return mcp_diagnostics_json(o);
    case mcp::Tool::WARNING_HISTORY: warning_history_json(o, true); break;
    }
    return !o.cut && o.n;
}

// POST /api/ess, form-encoded, any of the fields settings_from_form() reads.
void handle_ess_post(ControlExchange &io) {
    char why[120] = "", reply[200];
    listener_ess(view);
    ess::Settings s = view.settings;
    uint32_t ct_job = 0;
    bool verify_ct = io.hasArg("grid_ct") && io.arg("verify_ct") == "1";
    bool ok = settings_from_form(io, s, why, sizeof why) &&
              listener_ess_set(s, why, sizeof why, true, io.hasArg("tz"), &ct_job, verify_ct);
    if (ok && ct_job) {
        snprintf(reply, sizeof reply, "{\"ok\":true,\"ct_job\":%u,\"message\":\"Checking the inverter CT setting…\"}", unsigned(ct_job));
    } else if (ok) {
        const char *message = !strcmp(view.inverter.ess_layout, "absent")
            ? "Saved for when ESS is installed." : "ESS settings saved.";
        snprintf(reply, sizeof reply, "{\"ok\":true,\"message\":\"%s\"}", message);
    } else {
        snprintf(reply, sizeof reply, "{\"ok\":false,\"error\":\"%s\"}", why);
    }
    io.sendHeader("Cache-Control", "no-store");
    io.send(ok ? (ct_job ? 202 : 200) : 400, "application/json", reply);
}

// ---------------------------------------------------------------- the Multi's settings

void handle_multi_page() { server.send_P(200, "text/html", MULTI_HTML); }

// These two HTTP routes use the shared response buffer for one coherent
// snapshot. They stream from separate scratch space after releasing the bus lock.
using SettingsRead = vebus::Requester::SettingsRead;
static_assert(sizeof(SettingsRead) <= sizeof(control_storage), "Settings snapshot exceeds the web workspace");
class SettingsSnapshot {
  public:
    explicit SettingsSnapshot(InverterSetupView *setup = nullptr) : read(*new (control_storage) SettingsRead) {
        listener_settings(read, setup);
    }
    ~SettingsSnapshot() { read.~SettingsRead(); }
    SettingsSnapshot(const SettingsSnapshot &) = delete;
    SettingsSnapshot &operator=(const SettingsSnapshot &) = delete;
    SettingsRead &read;
};

uint8_t *const settings_file = reinterpret_cast<uint8_t *>(control_body);

// GET /api/settings: the settings read so far, each as [id, state, value, scale, offset, default, min,
// max, access]; state 0 not read yet, 1 not supported, 2 read, 3 failed. "file" says whether the
// .rvsc can be built, "file_problem" why not.
void handle_settings_get() {
    InverterSetupView setup;
    SettingsSnapshot snapshot(&setup);
    const auto &r = snapshot.read;
    int64_t end = r.finished >= 0 ? r.finished : esp_timer_get_time();
    const char *why = "";
    bool file = rvsc::ready(r, &why);
    Out o(json_fragment, sizeof json_fragment);
    o.add("{\"active\":%s,\"done\":%s,\"part\":\"%s\",\"step\":%d,\"progress\":%d,\"total\":%d,\"serial\":",
          tf(r.active), tf(r.done), vebus::Requester::part_name(r.part), r.step, vebus::Requester::progress(r),
          vebus::Requester::SETTINGS);
    o.str(r.serial);
    o.add(",\"firmware\":%lu,\"elapsed_s\":%.1f,\"read\":%d,\"unsupported\":%d,\"failed\":%d,\"grid_records\":%d,"
          "\"assistant_records\":%d,\"file\":%s,\"file_problem\":",
          (unsigned long)r.firmware, r.started < 0 ? 0.0 : (end - r.started) / 1e6, r.read, r.unsupported, r.failed,
          r.grid.count, r.assistants.count, tf(file));
    o.str(why);
    const bool legacy = r.grid_availability == vebus::Requester::GridAvailability::LEGACY_OMITTED;
    o.add(",\"version_bytes\":%u,\"backup_schema_version\":%u,\"grid_metadata\":\"%s\"",
          unsigned(r.version_bytes), legacy ? 2u : 4u,
          legacy ? "omitted_by_legacy_format" : r.grid.ended ? "device_records_complete" : "incomplete");
    o.add(",\"inspection\":%s,\"setup\":{\"status\":\"%s\",\"model\":", tf(r.inspection), setup.status);
    o.str(setup.model);
    o.add(",\"nominal_voltage\":%u,\"ess_setpoint_ram\":%u,\"can_upload\":%s,\"problem\":",
          unsigned(setup.nominal_voltage), unsigned(setup.ess_setpoint_ram), tf(setup.can_upload));
    o.str(r.inspection && r.problem ? r.problem : "");
    o.add(",\"ess_layout\":"); o.str(setup.ess_layout);
    o.add("},\"settings\":[");
    server.sendHeader("Cache-Control", "no-store");
    if (o.cut) {
        server.send(500, "application/json", "{\"error\":\"Settings header overflow\"}");
        return;
    }
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    for (int i = 0; i < vebus::Requester::SETTINGS; i++) {
        // A row has nine bounded integers. Send several rows per HTTP chunk.
        if (o.cap - o.n < 96) {
            if (!server.client().connected()) return;
            server.sendContent(o.p, o.n);
            o.n = 0;
        }
        const vebus::Requester::Setting &x = r.s[i];
        o.add("%s[%d,%u,%u,%d,%d,%u,%u,%u,%u]", i ? "," : "", i, x.state, x.value, x.scale, x.offset, x.def, x.min,
              x.max, x.access);
    }
    o.add("]}");
    if (o.cut) { server.client().stop(); return; }
    server.sendContent(o.p, o.n);
    server.sendContent("", 0);
}

// GET /api/settings.rvsc: the read as the VE.Bus settings file Venus's backup and VRM's Remote
// VEConfigure download write (rvsc.h), stamped with the time the read ended (0 if NTP had not set
// the clock).
void handle_settings_file() {
    char serial[16] = {};
    const char *why = nullptr;
    const size_t n = listener_build_settings_file(settings_file, CONTROL_BODY_BYTES, serial, sizeof serial, &why);
    server.sendHeader("Cache-Control", "no-store");
    if (why && *why) {
        char reply[160];
        snprintf(reply, sizeof reply, "{\"ok\":false,\"error\":\"no file: %s\"}", why);
        server.send(409, "application/json", reply);
        return;
    }
    if (n == 0) {
        server.send(500, "application/json", "{\"ok\":false,\"error\":\"the file does not fit\"}");
        return;
    }
    char disposition[80];
    snprintf(disposition, sizeof disposition, "attachment; filename=\"multi-settings-%s.rvsc\"", serial);
    server.sendHeader("Content-Disposition", disposition);
    server.send_P(200, "application/octet-stream", control_body, n);
}

// GET /api/compatibility.json: the public profile derived from a complete settings read.
void handle_compatibility_profile() {
    server.sendHeader("Cache-Control", "no-store");
    SettingsSnapshot snapshot;

    compatibility_profile::Profile profile;
    if (!compatibility_profile::prepare(snapshot.read, profile, nullptr)) {
        server.send(409, "application/json",
                    "{\"error\":\"This inverter's settings cannot be exported as a compatibility profile.\"}");
        return;
    }

    // Hex-encoded grid descriptors can outgrow the shared response buffer.
    server.sendHeader("Content-Disposition", "attachment; filename=\"compatibility.json\"");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    const bool sent = compatibility_profile::write_json(snapshot.read, profile,
        [](const char *data, size_t length, void *) -> bool {
            if (!server.client().connected()) return false;
            server.sendContent(data, length);
            return server.client().connected();
        }, nullptr);
    if (sent) server.sendContent("", 0);
    else server.client().stop();
}

// POST /api/settings/read: start reading every setting.
void handle_settings_read() {
    const bool inspection = server.arg("inspect") == "1";
    bool ok = listener_settings_read(inspection);
    server.sendHeader("Cache-Control", "no-store");
    server.send(ok ? 200 : 409, "application/json",
                ok ? "{\"ok\":true,\"message\":\"reading the Multi's settings\"}"
                   : "{\"ok\":false,\"error\":\"Wait for brain_zero to have a clear VE.Bus connection and for the current operation to finish\"}");
}

// ---------------------------------------------------------------- writing a settings file

size_t upload_len = 0;
bool upload_too_big = false;
char upload_name[48] = "";
web::UploadView upload_view;

// GET /api/upload, and the answer to the other upload requests: the file, what it would change against
// the Multi's latest read, the bus, and the write job.
void send_upload(int code, const char *error) {
    const UploadView &v = settings_upload_view();
    Out o(control_body, CONTROL_BODY_BYTES);
    o.add("{\"ok\":%s", tf(error == nullptr));
    if (error) {
        o.add(",\"error\":");
        o.str(error);
    }
    o.add(",\"state\":\"%s\",\"busy\":%s,\"message\":", v.state, tf(v.busy));
    o.str(v.message);
    o.add(",\"file\":{\"name\":");
    o.str(v.name);
    o.add(",\"bytes\":%u,\"serial\":", v.bytes);
    o.str(v.serial);
    o.add(",\"firmware\":%lu,\"saved\":%lu,\"form\":\"%s\",\"mk2vsc\":", (unsigned long)v.firmware,
          (unsigned long)v.saved, v.upload_form ? "upload" : "device");
    o.str(v.mk2vsc);
    o.add(",\"credentials\":%u},\"read\":{\"done\":%s,\"active\":%s,\"age_s\":%.0f},\"check\":{\"done\":%s,\"ok\":%s,\"why\":", v.credentials, tf(v.read_done),
          tf(v.read_active), v.read_age_s, tf(v.checked), tf(v.check_ok));
    o.str(v.check_why);
    o.add(",\"protected\":%s,\"restart\":%s,\"settings\":[", tf(v.protected_changes), tf(v.restart_required));
    for (int i = 0; i < v.settings; i++) o.add("%s[%u,%u,%u]", i ? "," : "", v.id[i], v.from[i], v.to[i]);
    o.add("],\"assistants\":%s,\"assistant_bytes\":%d,\"assistant_first\":%d,\"removes_assistants\":%s,"
          "\"adds_assistants\":%s},\"bus\":{\"master\":%s,\"ctl\":\"%s\"},\"write\":{\"active\":%s,\"step\":\"%s\","
          "\"progress\":%d,\"settings_written\":%d,\"records_written\":%d,\"index\":%d,"
          "\"access_only\":%s,\"authorized\":%u,\"access_requests\":%u,\"access_reply\":%d,\"config_sends\":%u,\"reset_sends\":%u}}",
          tf(v.assistants), v.assistant_bytes_differ, v.assistant_first_differ, tf(v.removes_assistants),
          tf(v.adds_assistants), tf(v.master), v.ctl, tf(v.write_active), v.write_step, v.write_progress,
          v.settings_written, v.records_written, v.write_index, tf(v.access_only), v.authorized,
          v.access_requests, v.access_reply, v.config_sends, v.reset_sends);
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(o.cut ? 500 : code, "application/json", o.cut ? "{\"ok\":false,\"error\":\"too long\"}" : control_body);
}

void handle_upload_get() { send_upload(200, nullptr); }

// POST /api/upload gathers the multipart file in the shared buffer before writing the response.
void handle_upload_chunk() {
    HTTPUpload &up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        mqtt_link::pause_for_settings();
        upload_len = 0;
        upload_too_big = false;
        snprintf(upload_name, sizeof upload_name, "%s", up.filename.c_str());
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (upload_len + up.currentSize > CONTROL_BODY_BYTES) {
            upload_too_big = true;
        } else if (!upload_too_big) {
            memcpy(settings_file + upload_len, up.buf, up.currentSize);
            upload_len += up.currentSize;
        }
    }
}

void handle_upload_post() {
    char why[160] = "";
    bool ok = false;
    if (upload_too_big) {
        snprintf(why, sizeof why, "the file is larger than %u bytes: not a single unit's .rvsc", (unsigned)CONTROL_BODY_BYTES);
    } else if (upload_len == 0) {
        snprintf(why, sizeof why, "no file received");
    } else {
        ok = listener_upload_load(settings_file, upload_len, upload_name, why, sizeof why);
    }
    vebus::erase_secret(settings_file, upload_len);
    upload_len = 0;
    send_upload(ok ? 200 : 400, ok ? nullptr : why);
}

// POST /api/upload/write, /cancel and /clear.
void handle_upload_write() {
    char why[160];
    bool ok = listener_upload_start(why, sizeof why, false);
    if (ok) security_log::add(security_log::Event::SETTINGS_FILE);
    send_upload(ok ? 200 : 409, ok ? nullptr : why);
}

// Separate diagnostic endpoint: sends embedded authorization only, never the file's changes.
void handle_upload_test_access() {
    char why[160];
    bool ok = listener_upload_start(why, sizeof why, true);
    send_upload(ok ? 200 : 409, ok ? nullptr : why);
}

void handle_upload_cancel() {
    char why[160];
    bool ok = listener_upload_cancel(why, sizeof why);
    send_upload(ok ? 200 : 409, ok ? nullptr : why);
}

void handle_upload_clear() {
    listener_upload_clear();
    send_upload(200, nullptr);
}

// ---------------------------------------------------------------- MQTT

void handle_mqtt_page() { server.send_P(200, "text/html", MQTT_HTML); }
#ifdef BRAIN_ZERO_BLE
void handle_battery_page() { server.send_P(200,"text/html",BATTERY_HTML); }

void bms_link_json(Out &o,const battery_ble::LinkView &s) {
    o.add("{\"state\":");o.str(battery_ble::state_name(s.state));
    o.add(",\"hci_connected\":%s",tf(s.hci_connected));
    o.add(",\"configured\":%s,\"connected\":%s,\"attempts\":%u,\"connections\":%u,\"notifications\":%u,\"dropped\":%u,\"retry_ms\":%u,\"last_error\":%d,\"rssi\":%d,\"stack_min_free\":%u,\"notification_age_s\":%.3f,\"accepted\":%u,\"refused\":%u,\"checksum_errors\":%u}",
          tf(s.configured),tf(s.connected),s.attempts,s.connections,s.notifications,s.dropped,s.retry_ms,s.last_error,s.rssi,s.stack_min_free,s.notification_age_s,s.decoder.accepted,s.decoder.refused,s.decoder.checksum_errors);
}
void handle_bms_get(ControlExchange &io) {
    BatterySettings cfg;listener_bms_settings(cfg);
    struct Snapshot {battery_ble::View ble;battery_bms::Snapshot bank;};
    std::unique_ptr<Snapshot> snapshot(new(std::nothrow) Snapshot);
    if(!snapshot){io.send(503,"application/json","{\"error\":\"Not enough memory for a settings snapshot\"}");return;}
    auto &v=snapshot->ble;battery_ble::view(v,esp_timer_get_time());
    const float measured_capacity=v.jk.capacity_ah;const auto measured_valid=v.jk.valid;
    if(cfg.ble.jk_capacity_ah>0){v.jk.capacity_ah=cfg.ble.jk_capacity_ah;v.jk.valid|=battery_bms::CAPACITY;}
    snapshot->bank=battery_bms::aggregate(v.jk,v.pace,cfg.ble.pace_capacity_ah);
    v.jk.capacity_ah=measured_capacity;v.jk.valid=measured_valid;
    const auto &bank=snapshot->bank;
    battery_control::View guard;
    const char *layout = listener_bms_guard(guard);
    Out o(control_body,CONTROL_BODY_BYTES);
    o.add("{\"ess_layout\":"); o.str(layout);
    o.add(",\"max_charge_w\":%d,\"settings\":{\"enabled\":%s,\"jk_address\":",listener_model_limits().charge_w,tf(cfg.ble.enabled));o.str(cfg.ble.jk_address);
    o.add(",\"pace_address\":");o.str(cfg.ble.pace_address);
    o.add(",\"jk_capacity_ah\":%.2f,\"pace_capacity_ah\":%.2f,\"soc_source\":%u,\"charge_guard\":%s,\"max_soc\":%u,\"max_cell_mv\":%u,\"max_delta_mv\":%u,\"limited_charge_w\":%u}",
          cfg.ble.jk_capacity_ah,cfg.ble.pace_capacity_ah,unsigned(cfg.control.soc_source),tf(cfg.control.charge_guard),cfg.control.max_soc,cfg.control.max_cell_mv,cfg.control.max_delta_mv,cfg.control.limited_charge_w);
    const battery_bms::Snapshot *packs[]={&v.jk,&v.pace,&bank};
    for(unsigned i=0;i<3;++i){o.add(",\"%s\":",battery_mqtt::peer_name(i));if(battery_mqtt::state_json(*packs[i],json_fragment,sizeof json_fragment))o.add("%s",json_fragment);else{o.cut=true;o.add("{}");}}
    o.add(",\"guard\":{\"enabled\":%s,\"limited\":%s,\"data_valid\":%s,\"charge_cap_w\":%d,\"reason\":",tf(guard.enabled),tf(guard.limited),tf(guard.data_valid),guard.charge_cap_w);o.str(guard.reason);o.add("},\"links\":{\"jk\":");bms_link_json(o,v.jk_link);o.add(",\"pace\":");bms_link_json(o,v.pace_link);
    o.add("},\"memory\":{\"ble_initialized\":%s,\"starting\":%s,\"deferred\":%s,\"heap_total\":%u,\"heap_used\":%u,\"heap_free\":%u,\"min_heap\":%u,\"largest_free_block\":%u}}",
          tf(v.initialized),tf(v.starting),tf(v.deferred),v.internal_heap_total,v.internal_heap_used,v.free_heap,v.min_free_heap,v.largest_free_block);
    io.sendHeader("Cache-Control","no-store");io.send(o.cut?500:200,"application/json",o.cut?"{\"error\":\"Battery snapshot overflow\"}":control_body);
}
void handle_bms_post(ControlExchange &io) {
    const auto update=firmware_maintenance::status(millis());
    if(update.active||update.pending){io.send(409,"application/json","{\"error\":\"Finish the current firmware update first.\"}");return;}
    static const char *allowed[]={"enabled","jk_address","pace_address","jk_capacity_ah","pace_capacity_ah","soc_source","charge_guard","max_soc","max_cell_mv","max_delta_mv","limited_charge_w"};
    bool unknown=io.args()==0 || io.args()>int(sizeof allowed/sizeof allowed[0]);
    for(int n=0;n<io.args();++n){const String key=io.argName(n);bool found=false;for(const auto *name:allowed)if(key==name)found=true;for(int j=0;j<n;++j)if(key==io.argName(j))found=false;if(!found)unknown=true;}
    BatterySettings cfg;listener_bms_settings(cfg);Fields f(io);char why[160]="";
    f.get("enabled",&cfg.ble.enabled);f.get_text("jk_address",cfg.ble.jk_address,sizeof cfg.ble.jk_address);f.get_text("pace_address",cfg.ble.pace_address,sizeof cfg.ble.pace_address);
    f.get("jk_capacity_ah",&cfg.ble.jk_capacity_ah,0,10000);f.get("pace_capacity_ah",&cfg.ble.pace_capacity_ah,0,10000);
    long value;if(f.get_long("soc_source",&value,0,3))cfg.control.soc_source=battery_control::SocSource(value);
    f.get("charge_guard",&cfg.control.charge_guard);
    if(f.get_long("max_soc",&value,0,100))cfg.control.max_soc=uint8_t(value);
    if(f.get_long("max_cell_mv",&value,0,4500))cfg.control.max_cell_mv=uint16_t(value);
    if(f.get_long("max_delta_mv",&value,0,1000))cfg.control.max_delta_mv=uint16_t(value);
    if(f.get_long("limited_charge_w",&value,0,ess::HARD_MAX_W))cfg.control.limited_charge_w=uint16_t(value);
    if(unknown || f.bad[0])snprintf(why,sizeof why,"Invalid battery setting");
    else if(cfg.control.soc_source==battery_control::SocSource::BANK && cfg.ble.pace_capacity_ah<=0)snprintf(why,sizeof why,"Set the PACE capacity before selecting combined SOC");
    else if(listener_bms_set(cfg,why,sizeof why)){handle_bms_get(io);return;}
    Out o(control_body,CONTROL_BODY_BYTES);o.add("{\"error\":");o.str(why);o.add("}");io.send(400,"application/json",control_body);
}
#endif

void battery_input_json(Out &o) {
    external_battery::View v; listener_battery_input(v);
    o.add("{\"enabled\":%s,\"connected\":%s,\"soc_valid\":%s,\"current_valid\":%s,\"voltage_valid\":%s,\"soc\":",
          tf(v.enabled),tf(v.connected),tf(v.soc_valid),tf(v.current_valid),tf(v.voltage_valid));
    if(v.soc_valid)o.add("%.2f",v.soc);else o.add("null");
    o.add(",\"voltage\":");if(v.voltage_valid)o.add("%.2f",v.voltage);else o.add("null");
    o.add(",\"external_current_a\":");if(v.current_valid)o.add("%.2f",v.external_current_a);else o.add("null");
    o.add(",\"soc_age_s\":%.3f,\"current_age_s\":%.3f,\"accepted\":%u,\"refused\":%u,\"topic\":",
          v.soc_age_s,v.current_age_s,v.accepted,v.refused);
    o.str(mqtt_link::battery_topic());
    o.add(",\"sync_verified\":%s,\"sync_target\":",tf(v.sync_verified));
    if(v.sync_sent)o.add("%.1f",v.sync_target);else o.add("null");
    o.add(",\"sync_age_s\":%.3f,\"sync_sent\":%u,\"sync_current_sent\":%u}",
          v.sync_age_s,v.sync_sent,v.sync_current_sent);
}
void handle_battery_input_get(ControlExchange &io) {
    Out o(control_body,CONTROL_BODY_BYTES);battery_input_json(o);
    io.sendHeader("Cache-Control","no-store");io.send(o.cut?500:200,"application/json",control_body);
}
void handle_battery_input_post(ControlExchange &io) {
    long enabled; Fields fields(io); char why[120]="";
    if(io.args()!=1 || !fields.get_long("enabled",&enabled,0,1) || fields.bad[0]) {
        io.send(400,"application/json","{\"error\":\"The request was refused.\"}");return;
    }
    if(!listener_battery_input_enabled(enabled!=0,why,sizeof why)) {
        Out o(control_body,CONTROL_BODY_BYTES);o.add("{\"error\":");o.str(why);o.add("}");
        io.send(500,"application/json",control_body);return;
    }
    handle_battery_input_get(io);
}
void handle_ess_lease_get(ControlExchange &io) {
    ess_lease::View v;listener_ess_lease(v);
    Out o(control_body,CONTROL_BODY_BYTES);
    o.add("{\"active\":%s,\"id\":",tf(v.active));o.str(v.id);
    o.add(",\"charge_w\":%d,\"remaining_s\":%u}",v.charge_w,v.remaining_s);
    io.sendHeader("Cache-Control","no-store");io.send(o.cut?500:200,"application/json",control_body);
}
void handle_ess_lease_post(ControlExchange &io) {
    const String id=io.arg("id");Fields fields(io);long ttl=0,watts=0,clear=0;
    const bool valid_id=id.length()==32 && strspn(id.c_str(),"0123456789abcdef")==32;
    const char *error=nullptr;
    if(!valid_id)error="The request was refused.";
    else if(io.hasArg("clear")) {
        if(io.args()!=2 || !fields.get_long("clear",&clear,1,1) || fields.bad[0])error="The request was refused.";
        else error=listener_ess_lease_clear(id.c_str());
    } else {
        if(io.args()!=3 || !fields.get_long("ttl_s",&ttl,5,60) ||
           !fields.get_long("charge_w",&watts,0,ess::HARD_MAX_W) || fields.bad[0])error="The request was refused.";
        else error=listener_ess_lease_set(id.c_str(),uint32_t(ttl),int(watts));
    }
    if(error) {
        Out o(control_body,CONTROL_BODY_BYTES);o.add("{\"error\":");o.str(error);o.add("}");
        io.send(!strcmp(error,"Another controller is active")?409:400,"application/json",control_body);return;
    }
    handle_ess_lease_get(io);
}

// GET /api/mqtt: {"settings":{...},"status":{...}}; the password is never sent, only whether one is set.
void handle_mqtt_get(ControlExchange &io) {
    ha::Settings m;
    listener_mqtt(m);
    mqtt_link::status_json(json_fragment, sizeof json_fragment);
    Out o(control_body, CONTROL_BODY_BYTES);
    o.add("{\"settings\":{\"enabled\":%d,\"host\":", m.enabled);
    o.str(m.host);
    o.add(",\"port\":%u,\"user\":", m.port);
    o.str(m.user);
    o.add(",\"password_set\":%s,\"base\":\"%s\",\"discovery\":%d,\"prefix\":\"%s\",\"interval_s\":%u},"
          "\"entities\":%d,\"status\":%s,\"battery_input\":",
          m.password[0] ? "true" : "false", m.base, m.discovery, m.prefix, m.interval_s, ha::entity_count(), json_fragment);
    battery_input_json(o);o.add("}");
    io.sendHeader("Cache-Control", "no-store");
    io.send(200, "application/json", control_body);
}

// POST /api/mqtt, form-encoded: enabled, host, port, user, password (left out or empty: unchanged),
// password_clear=1, base, discovery, prefix, interval_s. Saved, and the client reconnects with them.
void handle_mqtt_post(ControlExchange &io) {
    char why[120] = "", reply[200];
    ha::Settings m;
    listener_mqtt(m);
    Fields f(io);
    f.get("enabled", &m.enabled);
    f.get_text("host", m.host, sizeof m.host);
    long port;
    if (f.get_long("port", &port, 1, 65535)) m.port = (uint16_t)port;
    f.get_text("user", m.user, sizeof m.user);
    if (io.hasArg("password") && io.arg("password").length() > 0) f.get_text("password", m.password, sizeof m.password);
    if (io.arg("password_clear") == "1") m.password[0] = 0;
    f.get_text("base", m.base, sizeof m.base);
    f.get("discovery", &m.discovery);
    f.get_text("prefix", m.prefix, sizeof m.prefix);
    long interval;
    if (f.get_long("interval_s", &interval, 1, 3600)) m.interval_s = (uint16_t)interval;
    external_battery::View battery;listener_battery_input(battery);
    bool external_input=battery.enabled;f.get("external_input",&external_input);
    bool ok;
    if (f.bad[0]) {
        snprintf(why, sizeof why, "bad value for %s", f.bad);
        ok = false;
    } else if (!ha::validate(m,why,sizeof why)) {
        ok=false;
    } else if (m.enabled && !local_network::broker(m.host)) {
        snprintf(why, sizeof why, "Use a broker on your local network.");
        ok=false;
    } else if (m.enabled && (!m.user[0] || !m.password[0])) {
        // Not in ha::validate: that also checks settings read from flash, and would discard them.
        snprintf(why, sizeof why, "Enter the broker user name and password.");
        ok=false;
    } else if (io.hasArg("external_input") && !listener_battery_input_enabled(external_input,why,sizeof why)) {
        ok=false;
    } else {
        ok = listener_mqtt_set(m, why, sizeof why);
    }
    if (ok) {
        security_log::add(security_log::Event::MQTT_CHANGED);
        snprintf(reply, sizeof reply, "{\"ok\":true,\"message\":\"saved; %s\"}",
                 m.enabled ? "connecting to the broker" : "MQTT is off");
    } else {
        snprintf(reply, sizeof reply, "{\"ok\":false,\"error\":\"%s\"}", why);
    }
    io.sendHeader("Cache-Control", "no-store");
    io.send(ok ? 200 : 400, "application/json", reply);
}

}  // namespace

namespace {
using ControlHandler = void (*)(ControlExchange &);
struct ControlRoute {
    const char *name;
    ControlHandler read;
    ControlHandler write;
};

const ControlRoute CONTROL_ROUTES[] = {
    {"state", handle_state, nullptr},
    {"ess", handle_ess_get, handle_ess_post},
    {"ess/lease", handle_ess_lease_get, handle_ess_lease_post},
    {"battery-input", handle_battery_input_get, handle_battery_input_post},
#ifdef BRAIN_ZERO_BLE
    {"bms", handle_bms_get, handle_bms_post},
#endif
    {"inverter", handle_inverter_get, handle_inverter_post},
    {"charger/power", nullptr, handle_charge_power},
    {"charger", handle_charger_get, handle_charger_post},
    {"charger/read", nullptr, handle_charger_read},
    {"assist", handle_assist_get, handle_assist_post},
    {"assist/read", nullptr, handle_assist_read},
    {"system", handle_system_get, handle_system_post},
    {"ac-input", nullptr, [](ControlExchange &io) { handle_ac_input_post(io, false); }},
    {"ac-input/settings", nullptr, [](ControlExchange &io) { handle_ac_input_post(io, true); }},
    {"pv-disable", nullptr, [](ControlExchange &io) { handle_pv_post(io, false); }},
    {"pv-disable/settings", nullptr, [](ControlExchange &io) { handle_pv_post(io, true); }},
};
}

#ifdef BRAIN_ZERO_BLE
char *loop_scratch(size_t &capacity) { capacity=sizeof json_fragment;return json_fragment; }

#endif
#ifdef BRAIN_ZERO_INSTALLER
namespace {
void installer_ac_get(ControlExchange &io) {
    listener_ac_input_json(control_body, CONTROL_BODY_BYTES);
    io.send(200, "application/json", control_body);
}
void installer_pv_get(ControlExchange &io) {
    listener_pv_json(control_body, CONTROL_BODY_BYTES);
    io.send(200, "application/json", control_body);
}
void installer_ac_set(ControlExchange &io) { handle_ac_input_post(io,false); }
void installer_ac_config(ControlExchange &io) { handle_ac_input_post(io,true); }
void installer_pv_set(ControlExchange &io) { handle_pv_post(io,false); }
void installer_pv_config(ControlExchange &io) { handle_pv_post(io,true); }
void installer_access(ControlExchange &io) {
    const auto access=io.arg("access");
    const char *reason="Unknown inverter access mode";
    if(access.length()==1 && access[0]>='0' && access[0]<='2')
        reason=listener_set_inverter_access(access[0]-'0');
    Out o(control_body,CONTROL_BODY_BYTES);
    if(reason) { o.add("{\"error\":"); o.str(reason); o.add("}"); }
    else o.add("{\"ok\":true}");
    io.send(reason?409:200,"application/json",control_body);
}
void installer_heat(ControlExchange &io) {
    bool ok=listener_reset_low_heat();
    io.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Reset unavailable\"}");
}
void prepare_image(ControlExchange &io){
    uint32_t id=0,size=0;
    if(!decimal_u32(io.arg("id").c_str(),id)||!decimal_u32(io.arg("size").c_str(),size)){
        io.error(400,"Invalid firmware size or transfer ID.");return;
    }
    if(const char *error=installer_image::start(id,size,io.arg("proof").c_str()))io.error(409,error);
    else io.ok();
}
void installer_firmware(ControlExchange &io) { firmware_reply(200,nullptr,&io); }
void installer_release(ControlExchange &io) { firmware_release_reply(200,nullptr,&io); }
void installer_install(ControlExchange &io) { firmware_action(io,firmware_ota::Action::INSTALL); }
void installer_rollback(ControlExchange &io) { firmware_action(io,firmware_ota::Action::ROLLBACK); }
void installer_faults(ControlExchange &io) {
    char why[160]="";
    if(!listener_fault_report_read(why,sizeof why)){io.error(409,why);return;}
    io.ok();
}
void installer_event_log(ControlExchange &io){
    std::unique_ptr<char[]> log(new(std::nothrow) char[6144]);
    if(!log){io.error(503,"Insufficient memory.");return;}
    security_log::text(log.get(),6144);
    Out o(control_body,CONTROL_BODY_BYTES);o.add("{\"text\":");o.str(log.get());o.add("}");
    io.send(200,"application/json",control_body);
}
void installer_record_start(ControlExchange &io){
    uint32_t id=0;int status=bus_recorder::begin(id);
    if(status!=200){io.error(status,status==409?"A recording is running.":"Insufficient free memory.");return;}
    snprintf(control_body,CONTROL_BODY_BYTES,"{\"id\":%u}",unsigned(id));
    io.send(200,"application/json",control_body);
}
void installer_record_page(ControlExchange &io){
    uint32_t id=0,cursor=0;
    if(!decimal_u32(io.arg("id").c_str(),id)||!decimal_u32(io.arg("cursor").c_str(),cursor)){io.error(400,"Invalid recording cursor.");return;}
    std::unique_ptr<bus_recorder::Row[]> rows(new(std::nothrow) bus_recorder::Row[bus_recorder::BATCH]);
    bus_recorder::Page page;
    if(!rows){io.error(503,"Insufficient free memory.");return;}
    if(!bus_recorder::read(id,cursor,page,rows.get())){io.error(409,"Recording expired or cursor invalid.");return;}
    Out o(control_body,CONTROL_BODY_BYTES);
    o.add("{\"first\":%u,\"next\":%u,\"total\":%u,\"finished\":%s,\"rows\":[",
        unsigned(page.first),unsigned(page.next),unsigned(page.total),tf(page.finished));
    for(uint32_t i=page.first;i<page.next;++i){
        const auto &r=rows[i-page.first];
        o.add("%s[%u,%u,%u,%u,%u,%u,[",i==page.first?"":",",unsigned(r.offset_us),r.addr0,r.addr1,r.type,r.sequence,r.wire_bytes);
        for(uint8_t j=0;j<r.telemetry_bytes;++j)o.add("%s%u",j?",":"",r.telemetry[j]);
        o.add("]]");
    }
    o.add("]}");
    if(o.cut)io.error(500,"Recording page overflow.");else io.send(200,"application/json",control_body);
}
void installer_diagnostics(ControlExchange &io) { send_state(io,true); }
void installer_zones(ControlExchange &io) { io.send(200,"application/json",controller_time::names_json()); }
struct InstallerModel { uint8_t id; ControlHandler read,save; const char *fields; };
constexpr InstallerModel installerModels[] = {
#define MODEL(id, name, read, save, fields) {id,read,save,fields},
#include "installer_models.inc"
#undef MODEL
};
const InstallerModel *modelFor(uint8_t id) {
    for(const auto &model:installerModels) if(model.id==id)return &model;
    return nullptr;
}
}
bool installer_field(uint8_t id,uint8_t index,char *key,size_t capacity) {
    const auto *model=modelFor(id);
    if(!model || !index)return false;
    const char *p=model->fields;
    while(--index && *p){p=strchr(p,' ');if(!p)return false;++p;}
    size_t n=strcspn(p," ");
    if(!n || n>=capacity)return false;
    memcpy(key,p,n);key[n]=0;return true;
}
const char *installer_model(uint8_t id,bool edit,const cJSON *fields,int &status) {
    const auto *model=modelFor(id);
    ControlHandler fn=model?(edit?model->save:model->read):nullptr;
    if(!fn){status=400;return "{\"error\":\"Unsupported Dashboard setting\"}";}
    ControlExchange io(fields,control_body,CONTROL_BODY_BYTES,restart_trigger::Cause::INSTALLER_BLE);
    if(edit)security_log::soon(security_log::Event::SETTINGS_CHANGED);
    fn(io);status=io.status;return control_body;
}
#endif

const char *controller_request(const char *name, bool write, const cJSON *fields) {
    ControlExchange io(fields, control_body, CONTROL_BODY_BYTES);
    io.send(404, "application/json", "{\"error\":\"Unsupported controller operation\"}");
    for (const auto &route : CONTROL_ROUTES) {
        if (strcmp(route.name, name)) continue;
        const auto handle = write ? route.write : route.read;
        if (handle && write) security_log::soon(security_log::Event::SETTINGS_CHANGED);
        if (handle) handle(io);
        break;
    }
    const size_t len = strlen(control_body);
    const int header = snprintf(control_response, MQTT_HEADER_BYTES, "{\"status\":%d,\"data\":", io.status);
    memmove(control_response + header, control_body, len);
    control_response[header + len] = '}';
    control_response[header + len + 1] = 0;
    return control_response;
}

bool local_host(const String &host) {
    return host.equalsIgnoreCase(String(HOSTNAME) + ".local") || host.equalsIgnoreCase(String(unit_hostname()) + ".local") ||
           host.equalsIgnoreCase(String(LEGACY_HOSTNAME) + ".local") || host == WiFi.localIP().toString() ||
           (setup_ap && host == WiFi.softAPIP().toString());
}

void begin() {
    ui_prefs.begin("brain-ui", false);
#ifdef BRAIN_ZERO_BLE
    smartsolar::begin(ui_prefs);
#endif
    console_auth::begin(ui_prefs);
    vc_console::begin(console_auth::enabled() && ui_prefs.getBool("vc-discovery",false));
    security_log::begin();
    language = ui_prefs.getString("language", "en");
    if (!ui_language(language.c_str())) language = "en";
    device_settings::Network saved;
    device_settings::Network setup;
    const bool programmed = load_setup_network(setup);
    setup_network = setup;
    const bool saved_network = ui_prefs.getBytesLength("wifi") == sizeof saved &&
        ui_prefs.getBytes("wifi", &saved, sizeof saved) == sizeof saved && device_settings::valid(saved);
    setup_ap = programmed && (!console_auth::enabled() || !saved_network);
    if (programmed && !console_auth::enabled()) {
        network = setup;  // AUM-5-2: the password is chosen on the owner's setup network, nowhere else
    } else if (saved_network) {
        network = saved;
    } else if (programmed) {
        network = setup;
    } else {
        snprintf(network.ssid, sizeof network.ssid, "%s", WIFI_SSID);
        snprintf(network.password, sizeof network.password, "%s", WIFI_PASSWORD);
    }
    if (!device_settings::valid(network)) return;
    enabled = true;
    if (esp_reset_reason() != ESP_RST_SW) {
        wifi_gateway_cookie = 0;
    }
    if (wifi_gateway_cookie == WIFI_GATEWAY_VERIFIED && wifi_verified_gateway) {
        wifi_policy.observe_gateway(wifi_verified_gateway);
        wifi_policy.probe(true);
    }
    WiFi.persistent(false);
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            const auto &lost = info.wifi_sta_disconnected;
            if (lost.reason != WIFI_REASON_ASSOC_LEAVE) {
                disconnect_reason.store(lost.reason);
                ++disconnect_count;
#ifdef BRAIN_ZERO_BLE
                debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: disconnected reason=%u ap=%02X:%02X:%02X:%02X:%02X:%02X\n",
#else
                Serial0.printf("# wifi: disconnected reason=%u ap=%02X:%02X:%02X:%02X:%02X:%02X\n",
#endif
                               unsigned(lost.reason), lost.bssid[0], lost.bssid[1], lost.bssid[2],
                               lost.bssid[3], lost.bssid[4], lost.bssid[5]);
            }
            ++wifi_epoch;
        } else if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
            const auto &joined = info.wifi_sta_connected;
            int8_t tx_power = 0;
            esp_wifi_get_max_tx_power(&tx_power);
            uint8_t protocols = 0;
            esp_wifi_get_protocol(WIFI_IF_STA, &protocols);
            wifi_bandwidth_t width = WIFI_BW_HT20;
            const bool width_known = esp_wifi_get_bandwidth(WIFI_IF_STA, &width) == ESP_OK;
#ifdef BRAIN_ZERO_BLE
            debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: associated ap=%02X:%02X:%02X:%02X:%02X:%02X channel=%u auth=%u tx_qdbm=%d width=%u link=%u protocols=0x%02X\n",
#else
            Serial0.printf("# wifi: associated ap=%02X:%02X:%02X:%02X:%02X:%02X channel=%u auth=%u tx_qdbm=%d width=%u link=%u protocols=0x%02X\n",
#endif
                           joined.bssid[0], joined.bssid[1], joined.bssid[2], joined.bssid[3],
                           joined.bssid[4], joined.bssid[5], unsigned(joined.channel),
                           unsigned(joined.authmode), int(tx_power), width_known ? (width == WIFI_BW_HT20 ? 20u : 40u) : 0u,
                           radio_guard::link_mhz(), unsigned(protocols));
        } else if (event == ARDUINO_EVENT_WIFI_STA_LOST_IP || event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            ++wifi_epoch;
        }
    });
    server.on("/brand/brain-zero.svg", HTTP_GET, [] {
        server.sendHeader("Cache-Control", "no-cache");
        server.send_P(200, "image/svg+xml", BRAND_LOGO);
    });
    server.on("/brand/brain-zero-dark.svg", HTTP_GET, [] {
        server.sendHeader("Cache-Control", "no-cache");
        server.send_P(200, "image/svg+xml", BRAND_LOGO_DARK);
    });
    server.on("/brand/brain-zero-icon.svg", HTTP_GET, [] {
        server.sendHeader("Cache-Control", "no-cache");
        server.send_P(200, "image/svg+xml", BRAND_ICON);
    });
    server.on("/brand/brand.css", HTTP_GET, [] {
        server.sendHeader("Cache-Control", "no-cache");
        server.send_P(200, "text/css", BRAND_CSS);
    });
    private_route("/ui/operating.css", HTTP_GET, [] { server.send_P(200, "text/css", OPERATING_CSS); });
    private_route("/ui/operating.js", HTTP_GET, [] { server.send_P(200, "application/javascript", OPERATING_JS); });
    private_route("/ui/device-forms.js", HTTP_GET, [] { server.send_P(200, "application/javascript", DEVICE_FORMS_JS); });
    server.on("/ui/settings.css", HTTP_GET, [] { server.send_P(200, "text/css", DEVICE_CSS); });
    server.on("/ui/language.js", HTTP_GET, [] {
        const auto *current = ui_language(language.c_str());
        if (!current) current = ui_language("en");
        if (!server.hasArg("lang") && !strcmp(current->code, "en")) {
            server.sendHeader("Cache-Control", "no-store");
            server.send_P(200, "application/javascript", current->script, current->size);
            return;
        }
        const auto *requested = ui_language(server.arg("lang").c_str());
        if (requested && server.arg("v") == requested->revision) {
            server.sendHeader("Cache-Control", "public, max-age=31536000, immutable");
            if (strcmp(requested->code, "en")) server.sendHeader("Content-Encoding", "gzip");
            server.send_P(200, "application/javascript", requested->script, requested->size);
            return;
        }
        server.sendHeader("Cache-Control", "no-store");
        server.sendHeader("Location", String("/ui/language.js?lang=") + current->code + "&v=" + current->revision);
        server.send(302, "text/plain", "");
    });
    // Older pages may still request this after the locale bundle.
    server.on("/ui/translate.js", HTTP_GET, [] { server.send(200, "application/javascript", ""); });
    server.on("/login", HTTP_GET, [] {
        if (!console_auth::enabled()) { redirect("/setup"); return; }
        const String cookie = server.header("Cookie");
        if (firmware_host() && same_origin()) {
            if (console_auth::access(cookie, "", millis()) == console_auth::Access::SESSION) {
                redirect_after_login(); return;
            }
            const String session = console_auth::resume(cookie, millis());
            if (session.length()) {
                security_log::add(security_log::Event::SIGNED_IN);
                server.sendHeader("Set-Cookie", session);
                redirect_after_login(); return;
            }
        }
        server.sendHeader("Cache-Control", "no-store");
        server.sendHeader("X-Frame-Options", "DENY");
        server.send_P(200, "text/html", LOGIN_HTML);
    });
    server.on("/login", HTTP_POST, handle_login);
    server.on("/setup", HTTP_GET, [] {
        if (console_auth::enabled()) { redirect("/login"); return; }
        server.sendHeader("Cache-Control", "no-store");
        server.sendHeader("X-Frame-Options", "DENY");
        server.send_P(200, "text/html", SETUP_HTML);
    });
    server.on("/setup", HTTP_POST, handle_setup);
    server.on("/api/onboarding", HTTP_GET, handle_onboarding_identity);
    server.on("/logout", HTTP_POST, handle_logout);
    server.on("/login/logout", HTTP_POST, handle_logout);
    private_route("/system", HTTP_GET, handle_root);
    private_route("/settings", HTTP_GET, handle_root);
    private_route("/user-admin", HTTP_GET, handle_root);
    private_route("/charger", HTTP_GET, handle_root);
    private_route("/api/device", HTTP_GET, [] { ControlExchange io(server); handle_device(io); });
    private_route("/api/device/inverter-access", HTTP_POST, [] {
        const String value = server.arg("access");
        if (value.length() != 1 || value[0] < '0' || value[0] > '2') {
            console_error(400, "Unknown inverter access mode");
            return;
        }
        if (const char *error = listener_set_inverter_access(value[0] - '0')) console_error(409, error);
        else {
            settings_changed();
            server.send(200, "application/json", "{\"ok\":true}");
        }
    });
    private_route("/api/device/grid-support/reset-heat", HTTP_POST, [] {
        if (!same_origin()) { console_error(403, "Open the controller using its local address."); return; }
        if (!listener_reset_low_heat()) { console_error(409, "Reset unavailable"); return; }
        server.send(200,"application/json","{\"ok\":true}");
    });
    private_route("/api/device/language", HTTP_POST, [] { settings_changed(); ControlExchange io(server); handle_language(io); });
    private_route("/api/device/timezones", HTTP_GET, [] {
        server.send_P(200, "application/json", controller_time::names_json());
    });
    private_route("/api/device/timezone", HTTP_POST, [] { settings_changed(); ControlExchange io(server); handle_time_zone(io); });
    private_route("/api/device/password", HTTP_POST, [] { ControlExchange io(server); handle_console_password(io); });
    private_route("/api/device/token", HTTP_POST, [] { ControlExchange io(server); handle_console_token(io); });
#ifdef BRAIN_ZERO_INSTALLER
    private_route("/ui/nearby.js",HTTP_GET,[]{ server.send_P(200,"application/javascript",NEARBY_APPROVAL_JS); });
    private_route("/installer", HTTP_GET, [] {
        server.sendHeader("Cache-Control","no-store");
        server.send_P(200,"text/html",INSTALLER_INVITE_PAGE);
    });
    private_route("/api/device/installer/invite", HTTP_POST, invite_installer);
    private_route("/api/device/installer/nearby",HTTP_GET,[]{
        char json[120];installer_ble::nearby_status(json,sizeof json);
        server.sendHeader("Cache-Control","no-store");server.send(200,"application/json",json);
    });
    private_route("/api/device/installer/nearby",HTTP_POST,[]{
        const String decision=server.arg("decision");
        if((decision!="approve" && decision!="decline") || restart_shutdown || network_trial.pending() ||
           firmware_maintenance::state().active() || firmware_maintenance::state().pending() ||
           firmware_release_job::busy()){
            console_error(409,"The controller is busy.");return;
        }
        // A unit on its provisioned station can have no user-saved WLAN yet.
        // Preserve that working station when its first nearby phone is enrolled.
        if(decision=="approve" && !setup_ap && !installer_with_station &&
           installer_ble::nearby_matches(server.arg("id"))){
            if(!ui_prefs.putBool("ble-with-wifi",true)){console_error(503,"Could not save pairing preferences.");return;}
            installer_with_station=true;
        }
        if(!installer_ble::decide_nearby(server.arg("id"),decision=="approve")){
            console_error(409,"This pairing request is no longer available.");return;
        }
        server.sendHeader("Cache-Control","no-store");server.send(200,"application/json","{\"ok\":true}");
    });
    private_route("/api/device/installer/pair", HTTP_POST, [] {
        if (!setup_ap || server.client().localIP()!=WiFi.softAPIP() || network_trial.pending() ||
            setup_close_at || restart_shutdown) { console_error(409,"Join setup Wi-Fi to pair the phone.");return; }
        String reply;
        if (!installer_ble::open_window(reply)) {console_error(503,"Bluetooth could not start. Setup Wi-Fi is available.");return;}
        server.sendHeader("Cache-Control","no-store");
        server.send(200,"application/json",reply);
    });
#endif
    private_route("/api/device/wifi", HTTP_POST, [] { ControlExchange io(server); handle_network_test(io); });
    private_route("/api/device/wifi/scan", HTTP_GET, handle_network_scan);
    private_route("/api/device/log", HTTP_GET, handle_security_log);
    private_route("/api/device/erase", HTTP_POST, [] { ControlExchange io(server); handle_erase(io); });
    private_route("/api/device/wifi/keep", HTTP_POST, [] { ControlExchange io(server); handle_network_keep(io); });
    private_route("/api/device/wifi/forget", HTTP_POST, [] { ControlExchange io(server); handle_network_forget(io); });
    private_route("/api/device/wifi/revert", HTTP_POST, [] { ControlExchange io(server); handle_network_revert(io); });
    private_route("/api/device/victronconnect", HTTP_POST, [] {
        if (!on_home_interface() || setup_ap || network_trial.pending() || restart_shutdown) {
            console_error(409,"Use the saved Wi-Fi network after setup."); return;
        }
        const String value=server.arg("enabled");
        if (server.args()!=1 || (value!="0" && value!="1")) {
            console_error(400,"Select On or Off."); return;
        }
        const bool next=value=="1";
        if (next && !vc_console::identity.id[0]) { console_error(503,"Network identity unavailable."); return; }
        if (next!=vc_console::enabled && !ui_prefs.putBool("vc-discovery",next)) {
            console_error(503,"Could not save discovery preference."); return;
        }
        vc_console::enabled=next;
        if (!next) vc_console::stop();
        console_ok();
    });
    if (vc_console::identity.id[0]) server.on(vc_console::identity.path, HTTP_GET, [] {
        if (!vc_console::allowed(server) || !firmware_host()) { server.send(404); return; }
        char description[1280];
        const int n=vc_console::identity.description(description,sizeof description);
        if (n<=0 || n>=int(sizeof description)) { server.send(500); return; }
        server.sendHeader("Cache-Control","no-store");
        server.send(200,"text/xml; charset=utf-8",description);
    });
    auto landing=[] {
        server.sendHeader("Cache-Control","no-store");
        server.sendHeader("X-Frame-Options","DENY");
        server.send_P(200,"text/html; charset=utf-8",vc_console::landing);
    };
    auto gui=[landing] {
        if (!vc_console::allowed(server) || !firmware_host()) { server.send(404); return; }
        vc_console::launch.note(server.client().remoteIP(),millis());
        landing();
    };
    server.on("/gui-v2",HTTP_GET,gui);
    server.on("/gui-v2/",HTTP_GET,gui);
    server.on("/",HTTP_GET,[landing] {
        if (vc_console::allowed(server) && firmware_host() && !server.hasArg("dashboard")) {
            // VictronConnect 6.53 tests / before /gui-v2 using this short UA.
            // The subsequent browser navigation uses the phone's full UA.
            // This only selects a public link. /configure always requires login.
            const IPAddress peer=server.client().remoteIP();
            if (server.header("User-Agent")=="Mozilla/5.0") {
                vc_console::launch.note(peer,millis());
                landing(); return;
            }
            if (vc_console::launch.consume(peer,millis())) { landing(); return; }
        }
        if (console_allowed(false)) handle_root();
    });
    private_route("/configure", HTTP_GET, [] {
        if (!on_home_interface() || setup_ap || network_trial.pending()) { server.send(404); return; }
        server.sendHeader("Content-Encoding","gzip");
        server.sendHeader("Cache-Control","no-store");
        server.sendHeader("X-Frame-Options","DENY");
        server.sendHeader("Referrer-Policy","no-referrer");
        server.send_P(200,"text/html; charset=utf-8",
                      reinterpret_cast<const char *>(VC_EDITOR_GZ),sizeof(VC_EDITOR_GZ));
    });
    private_route("/diagnostics",HTTP_GET,[]{server.send_P(200,"text/html",DIAGNOSTICS_HTML);});
    private_route("/api/diagnostics",HTTP_GET,handle_diagnostics_get);
    private_route("/api/diagnostics/record",HTTP_POST,[] {
        uint32_t id;
        int status = bus_recorder::begin(id);
        if (status != 200) { console_error(status, status == 409 ? "A recording is running." : "Insufficient free memory."); return; }
        server.send(200,"text/plain",String(id));
    });
    private_route("/api/diagnostics/record",HTTP_GET,[] {
        uint32_t id = server.arg("id").toInt(), cursor = server.arg("cursor").toInt();
        std::unique_ptr<bus_recorder::Row[]> rows(new(std::nothrow) bus_recorder::Row[bus_recorder::BATCH]);
        bus_recorder::Page page;
        if (!rows) { console_error(503,"Insufficient free memory."); return; }
        if (!bus_recorder::read(id,cursor,page,rows.get())) { console_error(409,"Recording expired or cursor invalid."); return; }
        String csv;
        if (!csv.reserve((page.next-page.first)*96 + 32)) { console_error(503,"Insufficient free memory."); return; }
        char line[112];
        for (uint32_t i=page.first; i<page.next; ++i) {
            const auto &r = rows[i-page.first];
            int n=snprintf(line,sizeof(line),"%lu,%lu,%02X%02X,%02X,%u,%u,", (unsigned long)i,
                (unsigned long)r.offset_us,r.addr0,r.addr1,r.type,r.sequence,r.wire_bytes);
            for (uint8_t j=0; j<r.telemetry_bytes; ++j) n+=snprintf(line+n,sizeof(line)-n,"%02X",r.telemetry[j]);
            line[n++]='\n'; line[n]=0; csv+=line;
        }
        server.sendHeader("Cache-Control","no-store");
        server.sendHeader("X-First",String(page.first)); server.sendHeader("X-Next",String(page.next));
        server.sendHeader("X-Total",String(page.total)); server.sendHeader("X-Finished",page.finished ? "1" : "0");
        server.send(200,"text/csv",csv);
    });
#ifdef BRAIN_ZERO_BLE
    private_route("/api/diagnostics/crash",HTTP_GET,[]{
        if(!same_origin()){console_error(403,"Open the controller using its local address.");return;}
        if(const char *why=firmware_access()){console_error(403,why);return;}
        crash_dump::download(server);
    });
#endif
    private_route("/api/diagnostics/fault-report/read",HTTP_POST,handle_fault_report_read);
    private_route("/ess", HTTP_GET, handle_root);
    private_route("/inverter", HTTP_GET, handle_root);
    private_route("/api/ac-input",HTTP_GET,handle_ac_input_get);
    private_route("/api/pv-disable",HTTP_GET,handle_pv_get);
    private_route("/firmware", HTTP_GET, [] {
        if (!firmware_host()) { server.send(403, "text/plain", "Use the controller's local address."); return; }
        server.sendHeader("Cache-Control", "no-store");
        server.sendHeader("X-Frame-Options", "DENY");
        server.send_P(200, "text/html", FIRMWARE_HTML);
    });
    private_route("/api/firmware", HTTP_GET, [] {
        const bool local = firmware_host();
        firmware_reply(local ? 200 : 403, local ? nullptr : "Use the controller's local address.");
    });
    private_route("/api/firmware/release", HTTP_GET, [] {
        if (!firmware_host()) { firmware_release_reply(403, "Use the controller's local address."); return; }
        firmware_release_reply(200);
    });
    private_route("/api/firmware/release/check", HTTP_POST, firmware_release_check);
#ifdef BRAIN_ZERO_MP2_BENCH
    private_route("/api/firmware/mp2/preflight", HTTP_POST, finish_mp2_image_check, check_mp2_image_chunk);
    private_route("/api/firmware/mp2/stage", HTTP_POST, finish_mp2_image_check, check_mp2_image_chunk);
    private_route("/api/firmware/mp2/stage", HTTP_GET, [] {
        server.sendHeader("Cache-Control", "no-store");
        server.send(200, "application/json", bench_store.verified()
            ? "{\"stored_image_verified\":true,\"target\":2623570,\"programming_available\":false}"
            : "{\"stored_image_verified\":false,\"programming_available\":false}");
    });
#endif
    private_route("/api/firmware/release/stage", HTTP_POST, firmware_release_stage);
#ifdef BRAIN_ZERO_BLE
    private_route("/api/firmware/release/cancel",HTTP_POST,firmware_release_cancel);
#endif
    private_route("/api/firmware/update-mode", HTTP_POST, [] { ControlExchange io(server); update_mode(io);
    });
    private_route("/api/firmware/upload", HTTP_POST, finish_firmware_upload, firmware_upload_chunk);
    private_route("/api/firmware/install", HTTP_POST, [] { ControlExchange io(server); firmware_action(io,firmware_ota::Action::INSTALL); });
    private_route("/api/firmware/rollback", HTTP_POST, [] { ControlExchange io(server); firmware_action(io,firmware_ota::Action::ROLLBACK); });
    private_route("/api/firmware/keep", HTTP_POST, [] { ControlExchange io(server); keep_image(io);
    });
    private_route("/api/firmware/discard", HTTP_POST, [] { ControlExchange io(server); discard_image(io);
    });
    private_route("/api/warning-history", HTTP_GET, [] { ControlExchange io(server); handle_warning_history_get(io); });
    private_route("/mqtt", HTTP_GET, [] { redirect("/settings/mqtt"); });
    private_route("/settings/mqtt", HTTP_GET, handle_mqtt_page);
#ifdef BRAIN_ZERO_BLE
    private_route("/settings/battery", HTTP_GET, handle_battery_page);
    private_route("/settings/solar", HTTP_GET, [] {
        server.sendHeader("Cache-Control","no-store");
        server.sendHeader("X-Frame-Options","DENY");
        server.send_P(200,"text/html",SMARTSOLAR_HTML);
    });
    // /api/device requires a local console session, including for reads.
    private_route("/api/device/solar", HTTP_GET, [] {
        const size_t n=smartsolar::state_json(json_fragment,sizeof json_fragment,true);
        if (!n || n>=sizeof json_fragment || json_fragment[n-1]!='}') {
            console_error(503,"Charger readings unavailable."); return;
        }
        Out tail(json_fragment+n-1,sizeof json_fragment-n+1);
        if (smartsolar::enabled_mask()) listener_ess(view);
        solar_overview(tail,view.decision);
        tail.add("}");
        if (tail.cut) { console_error(503,"Charger readings unavailable."); return; }
        server.sendHeader("Cache-Control","no-store");
        server.send(200,"application/json",json_fragment);
    });
    private_route("/api/device/solar", HTTP_POST, [] {
        if (firmware_maintenance::state().active() || firmware_maintenance::state().pending() ||
            firmware_ota::uploading() || restart_shutdown) {
            console_error(409,"Wait for the update or restart to finish."); return;
        }
        const String slot=server.arg("slot"),action=server.arg("action");
        if (action=="schedule") {
            const String value=server.arg("enabled");
            if (!on_home_interface() || setup_ap || network_trial.pending()) {
                console_error(409,"Use the saved Wi-Fi network after setup."); return;
            }
            if (server.args()!=2 || (value!="0" && value!="1") ||
                (value=="1" && !smartsolar::enabled_mask())) {
                console_error(400,"Choose a charger before enabling solar assistance."); return;
            }
            if (!smartsolar::set_scheduled(ui_prefs,value=="1")) {
                console_error(503,"Could not save the solar preference."); return;
            }
            security_log::soon(security_log::Event::SETTINGS_CHANGED);
            console_ok(); return;
        }
        const bool remove=action=="remove";
        if (slot.length()!=1 || slot[0]<'1' || slot[0]>'4' ||
            (!remove && (action!="save" || server.arg("address").length()!=17 ||
                         server.arg("key").length()!=32))) {
            console_error(400,"Check the charger slot, Bluetooth address and Instant Readout key."); return;
        }
        const char *why=smartsolar::configure(ui_prefs,slot[0]-'1',remove,
                                              server.arg("address").c_str(),server.arg("key").c_str());
        if (why) { console_error(400,why); return; }
        mqtt_link::solar_changed();
        console_ok();
    });
#endif
    private_route("/multi", HTTP_GET, handle_multi_page);
    private_route("/api/settings", HTTP_GET, handle_settings_get);
    private_route("/api/settings.rvsc", HTTP_GET, handle_settings_file);
    private_route("/api/compatibility.json", HTTP_GET, handle_compatibility_profile);
    private_route("/api/settings/read", HTTP_POST, handle_settings_read);
    private_route("/api/upload", HTTP_GET, handle_upload_get);
    private_route("/api/upload", HTTP_POST, handle_upload_post, handle_upload_chunk);
    private_route("/api/upload/write", HTTP_POST, handle_upload_write);
    private_route("/api/upload/test-access", HTTP_POST, handle_upload_test_access);
    private_route("/api/upload/cancel", HTTP_POST, handle_upload_cancel);
    private_route("/api/upload/clear", HTTP_POST, handle_upload_clear);
    private_route("/api/mqtt", HTTP_GET, [] { ControlExchange io(server); handle_mqtt_get(io); });
    private_route("/api/mqtt", HTTP_POST, [] { ControlExchange io(server); handle_mqtt_post(io); });
    for (const auto &route : CONTROL_ROUTES) {
        const String path = String("/api/") + route.name;
        const auto read = route.read, write = route.write;
        if (read) private_route(path.c_str(), HTTP_GET, [read] {
            ControlExchange io(server);
            read(io);
        });
        if (write) private_route(path.c_str(), HTTP_POST, [write] {
            security_log::soon(security_log::Event::SETTINGS_CHANGED);
            ControlExchange io(server);
            write(io);
        });
    }
#ifdef BRAIN_ZERO_MCP  // an optional service, so GEC-3 would need a switch for it: not in product builds
    mcp::register_route(server, mcp_snapshot, control_body, 4096, [] { return console_allowed(true); });
#endif
    server.onNotFound([] { server.send(404, "text/plain", "not found"); });
    const char *headers[] = {OTA_TOKEN, OTA_SIZE, "Host", "Origin", "Content-Type", "Cookie", "Sec-Fetch-Site",
                             "MCP-Protocol-Version", "Mcp-Method", "Mcp-Name", "Accept-Encoding", "User-Agent"};
    server.collectHeaders(headers, sizeof headers / sizeof headers[0]);
    server.onUploadRequest([] { return console_allowed(false, false); });  // before the body is read
#ifdef BRAIN_ZERO_INSTALLER
    installer_with_station = console_auth::enabled() && (saved_network || ui_prefs.getBool("ble-with-wifi", false));
    installer_ble::begin(ui_prefs,console_auth::enabled());
    if (installer_ble::selected() && !installer_with_station) return;
#endif
    start_station();
}

void loop() {
    security_log::poll(millis());
    firmware_release_job::poll(listener_firmware_problem);
    if (!enabled) return;
    const uint32_t now = millis();
#ifdef BRAIN_ZERO_INSTALLER
    installer_ble::poll(console_auth::enabled() && !restart_shutdown && !network_trial.pending() &&
        !firmware_maintenance::state().active() && !firmware_maintenance::state().pending() &&
        !firmware_release_job::busy() && (setup_ap || uint32_t(served_ip)!=0));
    if (invite_at && int32_t(now - invite_at) >= 0) {
        invite_at = 0; invite_until = now + 180000; setup_ap = true;
        stop_http(); WiFi.setAutoReconnect(false); WiFi.mode(WIFI_OFF); cycle=Cycle::IDLE;
        start_station();
    }
    if (invite_until && ((!wifi_only_invite && installer_ble::selected()) || int32_t(now - invite_until) >= 0)) {
        if (!installer_ble::selected()) installer_ble::close_invitation();
        wifi_only_invite = false; invite_until = 0; setup_close_at = 0; setup_ap = false; stop_http();
        WiFi.setAutoReconnect(false); WiFi.mode(WIFI_OFF); cycle=Cycle::IDLE;
        start_station();
    }
    if (installer_ble::selected() && !installer_with_station && !restart_shutdown) {
        // Keep BLE ownership while testing explicitly requested STA credentials.
        // The HTTP server stays stopped throughout this mode.
        const auto action=network_trial.tick(now);
        if(action==device_settings::NetworkTrial::Action::JOIN) {
            stop_http();WiFi.setAutoReconnect(false);WiFi.mode(WIFI_STA);
            WiFi.setSleep(WIFI_PS_MIN_MODEM);WiFi.begin(candidate.ssid,candidate.password);
        } else if(action==device_settings::NetworkTrial::Action::REVERT) {
            candidate={};network_notice="Previous Wi-Fi network restored.";
        }
        if(network_trial.pending())return;
        if (WiFi.getMode()!=WIFI_OFF) { stop_http(); WiFi.setAutoReconnect(false); WiFi.mode(WIFI_OFF); }
        return;
    }
#endif
    if (setup_ap && !restart_shutdown) {
        const auto action = network_trial.tick(now);
        if (action != device_settings::NetworkTrial::Action::NONE) {
            WiFi.setAutoReconnect(false); WiFi.disconnect(false);
            if (action == device_settings::NetworkTrial::Action::JOIN) {
                WiFi.begin(candidate.ssid, candidate.password);
            } else {
                candidate = {}; network_notice = "Previous Wi-Fi network restored.";
            }
        }
        if (setup_close_at && int32_t(now - setup_close_at) >= 0) {
            setup_close_at = 0; setup_ap = false; stop_http();
            WiFi.softAPdisconnect(true);
            if (!radio_guard::holds()) WiFi.mode(WIFI_OFF);
            return;
        }
        if (!uint32_t(served_ip)) { server.begin(); served_ip = WiFi.softAPIP(); }
        server.handleClient();
#ifdef BRAIN_ZERO_MP2_BENCH
        if (bench_image.started || bench_image.failed) bench_image.reset();
#endif
        if (upload_len) { vebus::erase_secret(settings_file, upload_len); upload_len = 0; }
        if (firmware_upload.seen) {
            if (firmware_upload.owns) firmware_ota::discard("Firmware upload interrupted. Choose the file again.");
            firmware_upload = {};
        }
        return; // no gateway-restart policy on an intentionally internet-free setup network
    }
    if (!restart_shutdown) {
        const auto action = network_trial.tick(now);
        if (action != device_settings::NetworkTrial::Action::NONE) {
            wifi_policy = wifi_recovery::Policy{};
            wifi_gateway_cookie = 0;
            if (action == device_settings::NetworkTrial::Action::REVERT) {
                candidate = {};
                network_notice = "Previous Wi-Fi network restored.";
            }
            pause_station(now);
        }
    }
    if (cycle == Cycle::REASSOCIATING) {
        if (now - cycle_at < wifi_recovery::DISCONNECT_MS) return;
        cycle = Cycle::IDLE;
        start_station();
    }
    if (cycle == Cycle::DISCONNECTING) {
        if (now - cycle_at < wifi_recovery::DISCONNECT_MS) return;
        WiFi.mode(WIFI_OFF);
        cycle_at = now;
        cycle = Cycle::RADIO_OFF;
        return;
    }
    if (cycle == Cycle::RADIO_OFF) {
        if (restart_shutdown || now - cycle_at < wifi_recovery::RADIO_OFF_MS) return;
        cycle = Cycle::IDLE;
        start_station();
    }
    const IPAddress ip = WiFi.status() == WL_CONNECTED ? WiFi.localIP() : IPAddress();
    const bool has_ip = uint32_t(ip) != 0;
    const uint32_t epoch = wifi_epoch.load();
    if (!network_trial.pending()) probe_gateway_path(now, has_ip ? uint32_t(WiFi.gatewayIP()) : 0, epoch);
    if (!network_trial.pending() && wifi_policy.due(now, has_ip)) {
        cycle_station(now, has_ip ? "gateway unreachable" : "no IPv4 address");
        return;
    }
    if (ip != served_ip || epoch != served_epoch) {
        if (uint32_t(served_ip)) mqtt_link::station_lost();
        stop_http();
        served_epoch = epoch;
        if (has_ip) {
            server.begin();
            served_ip = ip;
            mdns_at = now - MDNS_RETRY_MS;
        }
    }
    if (has_ip) {
        refresh_mdns(ip, now);
        vc_console::tick(now,ip,!setup_ap && !restart_shutdown && !network_trial.pending() && console_auth::enabled());
        server.handleClient();
#ifdef BRAIN_ZERO_MP2_BENCH
        if (bench_image.started || bench_image.failed) bench_image.reset();
#endif
        if (upload_len) {
            vebus::erase_secret(settings_file, upload_len);
            upload_len = 0;
        }
        if (firmware_upload.seen) {
            if (firmware_upload.owns) firmware_ota::discard("Firmware upload interrupted. Choose the file again.");
            firmware_upload = {};
        }
    }
}

const UploadView &settings_upload_view() {
    listener_upload(upload_view);
    return upload_view;
}

void reconnect() {
    if (enabled) cycle_station(millis(), "USB request");
}

#ifdef BRAIN_ZERO_INSTALLER
bool installer_setup(bool add_phone) {
    if (!enabled || restart_shutdown || network_trial.pending() ||
        !(installer_with_station ? installer_network() : load_setup_network(setup_network)) ||
        !(add_phone ? installer_ble::add_phone() : installer_ble::forget())) return false;
    setup_ap=true; setup_close_at=0;
    if (installer_with_station) invite_until=millis()+180000;
    stop_http(); WiFi.setAutoReconnect(false); WiFi.mode(WIFI_OFF); cycle=Cycle::IDLE;
    start_station();
    return radio_guard::holds();
}
#endif

bool reset_wifi() {
    device_settings::Network fallback;
    if (!load_setup_network(fallback)) {
        snprintf(fallback.ssid, sizeof fallback.ssid, "%s", WIFI_SSID);
        snprintf(fallback.password, sizeof fallback.password, "%s", WIFI_PASSWORD);
    }
    if (!enabled || restart_shutdown || !device_settings::valid(fallback) ||
        (ui_prefs.isKey("wifi") && !ui_prefs.remove("wifi"))) return false;
#ifdef BRAIN_ZERO_INSTALLER
    if (!installer_ble::forget()) return false;
#endif
    network = fallback;
    if (load_setup_network(setup_network)) {
        setup_ap = true; setup_close_at = 0; stop_http();
        WiFi.disconnect(false); start_station(); cycle = Cycle::IDLE;
    }
    candidate = {};
    network_trial.cancel(millis());
    return true;
}

bool reset_password() {
#ifdef BRAIN_ZERO_INSTALLER
    if (!installer_ble::forget()) return false;
#endif
    if (!console_auth::reset()) return false;
    vc_console::enabled=false;
    vc_console::stop();
    if (ui_prefs.isKey("vc-discovery")) ui_prefs.remove("vc-discovery");
    security_log::add(security_log::Event::PASSWORD_RESET);
    device_settings::Network setup;
    if (enabled && !restart_shutdown && load_setup_network(setup)) {
        network = setup;  // never unclaimed on the everyday network
        setup_network = setup; setup_ap = true; setup_close_at = 0;
        stop_http(); WiFi.disconnect(false); start_station(); cycle = Cycle::IDLE;
        candidate = {};
        network_trial.cancel(millis());
    }
    return true;
}
void settings_changed() { security_log::soon(security_log::Event::SETTINGS_CHANGED); }
bool mqtt_station_ready() {
    return cycle == Cycle::IDLE && WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) &&
           (!wait_for_gateway || !wifi_policy.confirmed());
}
bool password_set() { return console_auth::enabled(); }

void begin_restart_shutdown() {
    restart_shutdown = true;
#ifdef BRAIN_ZERO_BLE
    debug_log::printf(debug_log::Target::UART_DEBUG,"# wifi: leaving access point before controller restart\r\n");
#else
    Serial0.println("# wifi: leaving access point before controller restart");
#endif
    pause_station(millis());
}

bool recovery_restart_ready() {
    return restart_shutdown && cycle == Cycle::RADIO_OFF &&
           millis() - cycle_at >= wifi_recovery::RADIO_OFF_MS;
}

void cancel_recovery_restart() {
    restart_shutdown = false;
}

size_t describe(char *out, size_t cap) {
    int n;
    if (!enabled) {
        n = snprintf(out, cap, "wifi=off (no password in wifi_secrets.h)");
#ifdef BRAIN_ZERO_INSTALLER
    } else if (installer_ble::selected() && !installer_with_station) {
        n = snprintf(out, cap, "wifi=off (installer Bluetooth)");
    } else if (setup_ap && (WiFi.getMode() & WIFI_AP)) {
        n = snprintf(out, cap, "wifi=setup AP %s", setup_network.ssid);
#endif
    } else if (WiFi.status() != WL_CONNECTED) {
        n = snprintf(out, cap, "wifi=connecting to %s", network_trial.testing() ? candidate.ssid : network.ssid);
    } else {
        n = snprintf(out, cap, "wifi=%s rssi=%d http://%s.local/", WiFi.localIP().toString().c_str(),
                     (int)WiFi.RSSI(), HOSTNAME);
    }
    return n > 0 ? (size_t)n : 0;
}

}  // namespace web
