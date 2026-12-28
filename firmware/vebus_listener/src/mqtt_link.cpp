#include "mqtt_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <new>

#include "esp_mac.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "victron_telemetry.h"
#include "vebus_state.h"
#include "web.h"
#include "local_network.h"
#ifdef BRAIN_ZERO_BLE
#include "battery_mqtt.h"
#include "smartsolar_ble.h"
#include "smartsolar_mqtt.h"
#include "mqtt_rpc_gate.h"
#endif

void listener_state(vebus::State &out);  // main.cpp
void listener_ess(web::EssView &out);    // main.cpp
bool listener_inverter_command(const char *key, const char *value, char *why, size_t cap);

namespace mqtt_link {

namespace {

struct Message {  // a command or Home Assistant's status, from the client's task to the Arduino loop
    char topic[160];
    char payload[1400];
    bool retained = false;
    int64_t received_at = 0;
};

ha::Settings cfg;  // what the client runs with; it keeps pointers into these strings
ha::Ids ids;
esp_mqtt_client_handle_t client = nullptr;
QueueHandle_t inbox = nullptr;
std::atomic<bool> up{false}, announce{false};
char status_topic[64], state_topic[64], command_filter[64], ha_status_topic[48];
char rpc_request_topic[48];
char battery_input_topic[80];
#ifdef BRAIN_ZERO_BLE
char bms_state_topic[80];
uint32_t bms_last_ms=0,bms_batch_ms=0;
unsigned bms_cursor=3;
uint32_t solar_last_ms=0;
bool solar_dirty=false;
#endif
char recent_write_ids[16][33];
unsigned next_write_id = 0;
uint32_t last_rpc_ms = 0;
#ifdef BRAIN_ZERO_BLE
// One Home Assistant request may wait for the outbox to drain; see mqtt_rpc_gate.h. It lives on
// the heap only while it waits: static RAM has a fixed budget (ram_budget.ld).
Message *rpc_pending = nullptr;
uint32_t rpc_answered = 0, rpc_deferred = 0, rpc_stale = 0, rpc_busy = 0, rpc_reply_failed = 0;
#endif
uint32_t published = 0, commands = 0, refused = 0;
uint32_t last_state_ms = 0, state_attempt_ms = 0;
bool state_now = false;
constexpr uint32_t WIFI_SETTLE_MS = 1500, DISCOVERY_GAP_MS = 180, GX_GAP_MS = 120;
constexpr int OUTBOX_LIMIT = 3072;
bool settings_paused = false;
uint32_t settings_activity_ms = 0;
uint32_t wifi_ready_at = 0, discovery_at = 0, gx_batch_at = 0;
int discovery_cursor = -1;
int limits_cursor = -1;
bool limits_again = false;
char last_command[112] = "";
char last_error[112] = "";  // written by the client's task
portMUX_TYPE error_lock = portMUX_INITIALIZER_UNLOCKED;

gx::Identity gx_id;
char gx_read_filter[32];
struct Refresh { gx::Request request; bool respond = false; };
Refresh gx_pending[4], gx_active;
unsigned gx_head = 0, gx_size = 0;
int gx_cursor = -1;
gx::Snapshot gx_snapshot;
uint32_t gx_last_ms = 0, gx_published = 0, gx_reads = 0, gx_refused = 0;

bool gx_queue(const gx::Request &request, bool respond) {
    if (gx_size == 4) return false;
    auto &p = gx_pending[(gx_head + gx_size++) % 4]; p.request = request; p.respond = respond;
    return true;
}
bool gx_options(const char *payload, gx::Request &r) {
    if (!*payload) return true;
    cJSON *root = cJSON_ParseWithLengthOpts(payload, strlen(payload) + 1, nullptr, 1);
    if (!root) return false;
    bool ok = cJSON_IsObject(root);
    auto *options = cJSON_GetObjectItemCaseSensitive(root, "keepalive-options");
    if (options && !cJSON_IsArray(options)) ok = false;
    cJSON *option = nullptr;
    cJSON_ArrayForEach(option, options) {
        if (cJSON_IsString(option) && !strcmp(option->valuestring, "suppress-republish")) r.suppress = true;
        auto *echo = cJSON_GetObjectItemCaseSensitive(option, "full-publish-completed-echo");
        if (echo) {
            if (!cJSON_IsString(echo) || strlen(echo->valuestring) >= sizeof r.echo) { ok = false; break; }
            for (const char *p = echo->valuestring; *p; ++p) if ((unsigned char)*p < 32 || (unsigned char)*p > 126) ok = false;
            snprintf(r.echo, sizeof r.echo, "%s", echo->valuestring);
        }
    }
    cJSON_Delete(root); return ok;
}

// Bounded work in the application loop. No calls here can set ESS or inverter
// parameters; all outgoing topics come from gx's fixed notification whitelist.
void gx_publish() {
    uint32_t ms = millis();
    if (ms - gx_batch_at < GX_GAP_MS) return;
    if (gx_cursor < 0 && !gx_size && ms - gx_last_ms >= 5000) {
        gx::Request periodic; gx_queue(periodic, false); gx_last_ms = ms;
    }
    if (gx_cursor < 0) {
        if (!gx_size) return;
        gx_active = gx_pending[gx_head]; gx_head = (gx_head + 1) % 4; --gx_size;
        gx_cursor = 0;
        if (gx_active.request.keepalive && gx_active.request.suppress) gx_cursor = gx::topic_count();
    }
    gx_batch_at = ms;
    // Refresh each small batch, including after backpressure or reconnection.
    listener_state(gx_snapshot.bus);
    external_battery::View battery;
#ifdef BRAIN_ZERO_BLE
    listener_selected_battery(battery);
#else
    listener_battery_input(battery);
#endif
    gx_snapshot.external_soc_valid=battery.soc_valid;
    gx_snapshot.external_voltage_valid=battery.voltage_valid;
    gx_snapshot.external_soc=battery.soc;
    gx_snapshot.external_voltage=battery.voltage;
    gx_snapshot.utc = time(nullptr);
    if (gx_snapshot.utc < 1767225600) gx_snapshot.utc = 0;
    gx_snapshot.now = esp_timer_get_time();
    char topic[160], payload[384];
    for (int budget = 0; budget < 2 && gx_cursor >= 0; ++budget) {
        while (gx_cursor < gx::topic_count() && !gx::matches(gx_active.request, gx_cursor)) ++gx_cursor;
        bool end = gx_cursor == gx::topic_count();
        if (end && !gx_active.respond) { gx_cursor = -1; break; }
        bool ok = end ? gx::completion(gx_id, gx_active.request, gx_snapshot.utc, topic, sizeof topic, payload, sizeof payload) :
                        gx::notification(gx_cursor, gx_id, gx_snapshot, topic, sizeof topic, payload, sizeof payload);
        // This ESP-IDF MQTT version marks the next queued packet with ID 0 as
        // transmitted after deleting a QoS-0 packet. Bursts of queued QoS-0
        // notifications therefore strand alternate packets until expiry.
        // QoS 1 gives every notification a distinct ID and broker acknowledgement.
        if (ok && esp_mqtt_client_enqueue(client, topic, payload, strlen(payload), 1, 0, true) < 0) return;
        if (ok) ++gx_published;
        if (end) gx_cursor = -1; else ++gx_cursor;
    }
}

bool broker_login() { return cfg.user[0] && cfg.password[0]; }

void set_error(const char *text) {
    portENTER_CRITICAL(&error_lock);
    snprintf(last_error, sizeof last_error, "%s", text);
    portEXIT_CRITICAL(&error_lock);
}

// In the client's task.
void on_event(void *, esp_event_base_t, int32_t id, void *data) {
    auto *e = static_cast<esp_mqtt_event_handle_t>(data);
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        set_error("");
        esp_mqtt_client_publish(e->client, status_topic, "online", 0, 1, 1);
        esp_mqtt_client_subscribe(e->client, command_filter, 1);
        esp_mqtt_client_subscribe(e->client, ha_status_topic, 1);
        esp_mqtt_client_subscribe(e->client, gx_read_filter, 0);
        esp_mqtt_client_subscribe(e->client, rpc_request_topic, 0);
        esp_mqtt_client_subscribe(e->client, battery_input_topic, 1);
        announce = true;  // the discovery messages go out from the Arduino loop
        up = true;
        break;
    case MQTT_EVENT_DISCONNECTED:
        up = false;
        break;
    case MQTT_EVENT_DATA: {
        bool whole = e->current_data_offset == 0 && e->data_len == e->total_data_len;
        if (!whole || e->topic_len <= 0 || e->topic_len >= (int)sizeof(Message::topic) ||
            e->data_len < 0 || e->data_len >= (int)sizeof(Message::payload) || memchr(e->data, 0, e->data_len)) {
            break;  // nothing we listen to is that long
        }
        auto *m = new (std::nothrow) Message;
        if (!m) break;
        memcpy(m->topic, e->topic, e->topic_len);
        m->topic[e->topic_len] = 0;
        memcpy(m->payload, e->data, e->data_len);
        m->payload[e->data_len] = 0;
        m->retained = e->retain;
        m->received_at = esp_timer_get_time();
        if (xQueueSend(inbox, &m, 0) != pdPASS) delete m;
        break;
    }
    case MQTT_EVENT_ERROR: {
        char text[112];
        const esp_mqtt_error_codes_t *err = e->error_handle;
        if (err && err->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            int code = err->connect_return_code;
            snprintf(text, sizeof text, "the broker refused the connection: %s (code %d)",
                     code == MQTT_CONNECTION_REFUSE_BAD_USERNAME || code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED
                         ? "user name or password not accepted"
                         : code == MQTT_CONNECTION_REFUSE_ID_REJECTED ? "client id rejected" : "refused",
                     code);
        } else if (err && err->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            snprintf(text, sizeof text, "no connection to %s:%u (socket error %d)", cfg.host, cfg.port,
                     err->esp_transport_sock_errno);
        } else {
            snprintf(text, sizeof text, "MQTT error");
        }
        set_error(text);
        break;
    }
    default:
        break;
    }
}

void start() {
    if (!cfg.enabled || !cfg.host[0]) return;
    snprintf(status_topic, sizeof status_topic, "%s/status", cfg.base);
    snprintf(state_topic, sizeof state_topic, "%s/state", cfg.base);
    snprintf(command_filter, sizeof command_filter, "%s/+/set", cfg.base);
    snprintf(ha_status_topic, sizeof ha_status_topic, "%s/status", cfg.prefix);
    snprintf(gx_read_filter, sizeof gx_read_filter, "R/%s/#", gx_id.installation);
    snprintf(rpc_request_topic, sizeof rpc_request_topic, "brain_zero/%s/request", gx_id.installation);
    snprintf(battery_input_topic, sizeof battery_input_topic, "%s/external_battery", cfg.base);
    esp_mqtt_client_config_t c = {};
    c.host = cfg.host;
    c.port = cfg.port;
    c.client_id = ids.node;
    c.username = cfg.user;
    c.password = cfg.password;
    c.lwt_topic = status_topic;  // Home Assistant shows every entity unavailable when we drop off
    c.lwt_msg = "offline";
    c.lwt_qos = 1;
    c.lwt_retain = 1;
    c.keepalive = 30;
    c.buffer_size = 1536;  // the largest discovery message is about 600 bytes
    c.out_buffer_size = 1536;
    c.network_timeout_ms = 5000;
    c.reconnect_timeout_ms = 10000;
    c.task_stack = 6144;
    c.transport = MQTT_TRANSPORT_OVER_TCP;
    client = esp_mqtt_client_init(&c);
    if (!client) {
        set_error("could not start the MQTT client");
        return;
    }
    esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, on_event, nullptr);
    if (esp_mqtt_client_start(client) != ESP_OK) {
        esp_mqtt_client_destroy(client);
        client = nullptr;
        set_error("could not start the MQTT client");
    }
}

void stop(bool notify) {
    listener_battery_input_connection(false);
    if (!client) return;
    if (notify && up) esp_mqtt_client_publish(client, status_topic, "offline", 0, 1, 1);
    esp_mqtt_client_stop(client);
    esp_mqtt_client_destroy(client);
    client = nullptr;
    up = false;
    announce = false;
    discovery_cursor = -1;
    wifi_ready_at = 0;
    gx_cursor = -1; gx_head = gx_size = 0;
    set_error("");
}

// No client, and nothing received earlier is acted on.
void lock(bool notify = true) {
    stop(notify);
    Message *message;
    while (inbox && xQueueReceive(inbox, &message, 0) == pdPASS) delete message;
#ifdef BRAIN_ZERO_BLE
    delete rpc_pending;
    rpc_pending = nullptr;
#endif
    wifi_ready_at = 0;
}

// Send retained discovery gradually so reconnecting does not allocate every
// entity's message at once. With discovery off, send the same tombstones.
void publish_discovery(uint32_t now) {
    if (now - discovery_at < DISCOVERY_GAP_MS) return;
    static char topic[160];
#ifdef BRAIN_ZERO_BLE
    size_t capacity;
    char *payload = web::loop_scratch(capacity);
#else
    static char payload[1024];
    constexpr size_t capacity = sizeof payload;
#endif
    // Re-publish only affected number entities when model or voltage changes.
    // Leave the full discovery sweep (including the BMS entities) uninterrupted.
    if (discovery_cursor < 0 && limits_cursor >= 0) {
        while (limits_cursor < ha::entity_count() && !ha::model_number(limits_cursor)) ++limits_cursor;
        if (limits_cursor < ha::entity_count()) {
            if (ha::discovery(limits_cursor,cfg,ids,!cfg.discovery,topic,sizeof topic,payload,capacity) &&
                esp_mqtt_client_enqueue(client,topic,payload,strlen(payload),1,1,true) >= 0) ++limits_cursor;
            discovery_at=now;
        } else { limits_cursor=limits_again ? 0 : -1; limits_again=false; }
        return;
    }
    if (discovery_cursor < 0) return;
    discovery_at = now;
#ifdef BRAIN_ZERO_BLE
    const int base_count=ha::entity_count();
    bool ready;
    if(discovery_cursor<base_count)ready=ha::discovery(discovery_cursor,cfg,ids,!cfg.discovery,topic,sizeof topic,payload,capacity);
    else if (discovery_cursor>=base_count+battery_mqtt::entity_count()) {
        ready=smartsolar::discovery(discovery_cursor-base_count-battery_mqtt::entity_count(),
                                    smartsolar::enabled_mask(),cfg,ids,topic,sizeof topic,payload,capacity);
    } else {
        BatterySettings b;listener_bms_settings(b);
        ready=battery_mqtt::discovery(discovery_cursor-base_count,cfg,ids,!cfg.discovery || !b.ble.enabled,
                                      topic,sizeof topic,payload,capacity);
    }
    if (ready) {
#else
    if (ha::discovery(discovery_cursor, cfg, ids, !cfg.discovery, topic, sizeof topic, payload, capacity)) {
#endif
        if (esp_mqtt_client_enqueue(client, topic, payload, strlen(payload), 1, 1, true) < 0) return;
        ++published;
    }
#ifdef BRAIN_ZERO_BLE
    if (++discovery_cursor >= base_count+battery_mqtt::entity_count()+smartsolar::entity_count()) discovery_cursor = -1;
#else
    if (++discovery_cursor >= ha::entity_count()) discovery_cursor = -1;
#endif
}

bool publish_state() {
    static vebus::State st;
    static web::EssView v;
#ifndef BRAIN_ZERO_BLE
    static char json[2048];
#endif
    listener_state(st);
    listener_ess(v);
    const auto &l=v.limits;
    if (l.grid_w!=ids.limits.grid_w || l.charge_w!=ids.limits.charge_w ||
        l.discharge_w!=ids.limits.discharge_w || l.input_da!=ids.limits.input_da) {
        ids.limits=l;
        if(limits_cursor < 0) limits_cursor=0; else limits_again=true;
    }
    ha::Extra x;
    x.rssi = WiFi.RSSI();
    x.uptime_s = millis() / 1000;
#ifdef BRAIN_ZERO_BLE
    size_t capacity;char *const state_scratch=web::loop_scratch(capacity);
    size_t n = ha::state_json(st, v, esp_timer_get_time(), x, state_scratch, capacity);
    if (!n || esp_mqtt_client_enqueue(client, state_topic, state_scratch, n, 0, 0, true) < 0) return false;
#else
    size_t n = ha::state_json(st, v, esp_timer_get_time(), x, json, sizeof json);
    if (!n || esp_mqtt_client_enqueue(client, state_topic, json, n, 0, 0, true) < 0) return false;
#endif
    ++published;
    return true;
}

#ifdef BRAIN_ZERO_BLE
void publish_solar(uint32_t ms) {
    // Cap the telemetry interval so an expired MPPT is promptly withdrawn even
    // if the main state topic is set to an hourly interval. No retained state.
    const unsigned interval=cfg.interval_s<5 ? cfg.interval_s*1000u : 5000u;
    if (!solar_dirty && (!smartsolar::enabled_mask() || ms-solar_last_ms<interval)) return;
    if (ms-solar_last_ms<200) return;
    solar_last_ms=ms;
    size_t cap;
    char *out=web::loop_scratch(cap);
    const size_t n=smartsolar::state_json(out,cap);
    char topic[64];
    snprintf(topic,sizeof topic,"%s/solar",cfg.base);
    if (n && esp_mqtt_client_enqueue(client,topic,out,n,0,0,true)>=0) {
        solar_dirty=false;
        ++published;
    }
}

// Release the measurement stack frame before MQTT allocates/copies its outbox.
__attribute__((noinline)) size_t bms_payload(const BatterySettings &settings,unsigned peer,char *out,size_t capacity) {
    battery_ble::View view;battery_ble::view(view,esp_timer_get_time());
    if(peer==0)return battery_mqtt::state_json(view.jk,out,capacity);
    if(peer==1)return battery_mqtt::state_json(view.pace,out,capacity);
    if(settings.ble.jk_capacity_ah>0) {view.jk.capacity_ah=settings.ble.jk_capacity_ah;view.jk.valid|=battery_bms::CAPACITY;}
    const auto bank=battery_bms::aggregate(view.jk,view.pace,settings.ble.pace_capacity_ah);
    return battery_mqtt::state_json(bank,out,capacity);
}

void publish_bms(uint32_t ms) {
    if(bms_cursor>=3 && ms-bms_last_ms>=uint32_t(cfg.interval_s)*1000u) {bms_cursor=0;bms_last_ms=ms;}
    if(bms_cursor>=3 || ms-bms_batch_ms<120)return;
    bms_batch_ms=ms;
    BatterySettings settings;listener_bms_settings(settings);
    if(!settings.ble.enabled) {bms_cursor=3;return;}
    size_t capacity;char *const state_scratch=web::loop_scratch(capacity);
    const size_t n=bms_payload(settings,bms_cursor,state_scratch,capacity);
    snprintf(bms_state_topic,sizeof bms_state_topic,"%s/bms/%s",cfg.base,battery_mqtt::peer_name(bms_cursor));
    if(n && esp_mqtt_client_enqueue(client,bms_state_topic,state_scratch,n,1,0,true)>=0) {++bms_cursor;++published;}
}

#endif
bool request_id(const char *id) {
    return id && strlen(id) == 32 && strspn(id, "0123456789abcdef") == 32;
}

bool valid_fields(const cJSON *fields) {
    if (!cJSON_IsObject(fields) || cJSON_GetArraySize(fields) > 40) return false;
    const cJSON *field = nullptr;
    cJSON_ArrayForEach(field, fields) {
        if (!field->string || !*field->string || strlen(field->string) > 32 ||
            !cJSON_IsString(field) || strlen(field->valuestring) > 128 ||
            cJSON_GetObjectItemCaseSensitive(fields, field->string) != field) return false;
    }
    return true;
}

#ifdef BRAIN_ZERO_BLE
// Called only once mqtt_rpc::gate() says ANSWER.
#endif
void controller_rpc(const Message &m) {
#ifdef BRAIN_ZERO_BLE
    last_rpc_ms = millis();
#else
    const uint32_t now_ms = millis();
    if (m.retained || !up || !client || now_ms - last_rpc_ms < 100 ||
        esp_timer_get_time() - m.received_at > 3000000 ||
        esp_mqtt_client_get_outbox_size(client) >= OUTBOX_LIMIT) return;
    last_rpc_ms = now_ms;
#endif
    cJSON *root = cJSON_ParseWithLengthOpts(m.payload, strlen(m.payload) + 1, nullptr, 1);
    const auto *id = cJSON_GetObjectItemCaseSensitive(root, "id");
    if (!cJSON_IsString(id) || !request_id(id->valuestring)) {
        cJSON_Delete(root);
        return;
    }
    const auto *path = cJSON_GetObjectItemCaseSensitive(root, "path");
    const auto *op = cJSON_GetObjectItemCaseSensitive(root, "op");
    const auto *fields = cJSON_GetObjectItemCaseSensitive(root, "fields");
    const auto *expiry = cJSON_GetObjectItemCaseSensitive(root, "expires");
    const bool write = cJSON_IsString(op) && !strcmp(op->valuestring, "set");
    const bool read = cJSON_IsString(op) && !strcmp(op->valuestring, "get");
    const auto now = time(nullptr);
    const char *response;
    if (!(read || write) || !cJSON_IsString(path) || !valid_fields(fields) ||
        (read && fields->child)) {
        response = "{\"status\":400,\"data\":{\"error\":\"Invalid controller request\"}}";
    } else if (write && (now < 1767225600 || !cJSON_IsNumber(expiry) ||
               expiry->valuedouble <= now || expiry->valuedouble > double(now) + 10)) {
        response = "{\"status\":409,\"data\":{\"error\":\"Command expired or controller clock is not ready\"}}";
    } else {
        if (write) {
            for (const auto &previous : recent_write_ids) {
                if (!strcmp(previous, id->valuestring)) {
                    cJSON_Delete(root);
                    return;
                }
            }
            memcpy(recent_write_ids[next_write_id], id->valuestring, 33);
            next_write_id = (next_write_id + 1) % 16;
        }
        response = web::controller_request(path->valuestring, write, fields);
    }
    char topic[80];
    snprintf(topic, sizeof topic, "brain_zero/%s/reply/%s", gx_id.installation, id->valuestring);
    cJSON_Delete(root);
    // QoS 1 acknowledges the response to the controller and gives it a distinct outbox ID.
#ifdef BRAIN_ZERO_BLE
    if (esp_mqtt_client_enqueue(client, topic, response, strlen(response), 1, 0, true) < 0) ++rpc_reply_failed;
    else ++rpc_answered;
#else
    esp_mqtt_client_enqueue(client, topic, response, strlen(response), 1, 0, true);
#endif
    if (write) state_now = true;
}

#ifdef BRAIN_ZERO_BLE
// True once the request is answered or dropped; false while it must wait.
bool serve_rpc(const Message &m) {
    const bool connected = up && client;
    switch (mqtt_rpc::gate(m.retained, connected, millis() - last_rpc_ms, esp_timer_get_time() - m.received_at,
                           connected ? esp_mqtt_client_get_outbox_size(client) : 0, OUTBOX_LIMIT)) {
    case mqtt_rpc::Gate::ANSWER: controller_rpc(m); return true;
    case mqtt_rpc::Gate::WAIT: return false;
    case mqtt_rpc::Gate::DROP_STALE: ++rpc_stale; return true;
    case mqtt_rpc::Gate::IGNORE: return true;
    }
    return true;
}

void receive_rpc(const Message &m) {
    // Home Assistant sends its next request only after a reply or its own timeout, by which time a
    // waiting one is stale. A second client's overlapping request is refused, and counted.
    if (rpc_pending) {
        if (!serve_rpc(*rpc_pending)) {
            ++rpc_busy;
            return;
        }
        delete rpc_pending;
        rpc_pending = nullptr;
    }
    if (serve_rpc(m)) return;
    rpc_pending = new (std::nothrow) Message(m);
    if (rpc_pending) ++rpc_deferred;
    else ++rpc_busy;
}

#endif
void handle(const Message &m) {
    if (!strcmp(m.topic, battery_input_topic)) {
        const char *why;
        listener_battery_input_message(m.payload, strlen(m.payload), m.retained, m.received_at, &why);
        return;
    }
    if (!strcmp(m.topic, rpc_request_topic)) {
#ifdef BRAIN_ZERO_BLE
        receive_rpc(m);
#else
        controller_rpc(m);
#endif
        return;
    }
    gx::Request request;
    if (!strncmp(m.topic, "R/", 2)) {
        if (m.retained || esp_timer_get_time() - m.received_at > 3000000 ||
            !gx::read_request(gx_id, m.topic, request) ||
            (request.keepalive && !gx_options(m.payload, request)) || !gx_queue(request, true)) ++gx_refused;
        else ++gx_reads;
        return;
    }
    if (!strcmp(m.topic, ha_status_topic)) {  // Home Assistant restarted: announce again
        if (!strcmp(m.payload, "online") && discovery_cursor < 0) announce = true;
        return;
    }
    char key[32], why[120] = "";
    if (!ha::command_key(cfg, m.topic, strlen(m.topic), key, sizeof key)) return;
    commands++;
    // Every command, not only the inverter's: a kept or delayed one would replay an old setting on reconnect.
    if (m.retained || esp_timer_get_time() - m.received_at > 3000000) {
        snprintf(why, sizeof why, "Retained or expired inverter commands are refused; publish a fresh command");
        refused++;
        snprintf(last_command, sizeof last_command, "%s = %s: %s", key, m.payload, why);
        state_now = true;
        return;
    }
    static web::EssView v;
    listener_ess(v);
    ess::Settings s = v.settings;
    // Saved to flash within a minute rather than at once: automations may send setpoints often.
    bool ok;
    if (inverter::command_key(key)) {
        ok = listener_inverter_command(key, m.payload, why, sizeof why);
    } else {
        ok = ha::apply_command(key, m.payload, s, why, sizeof why) && listener_ess_set(s, why, sizeof why, false);
    }
    if (!ok) refused++;
    else web::settings_changed();
    snprintf(last_command, sizeof last_command, "%s = %s: %s", key, m.payload, ok ? (inverter::command_key(key) ? "queued" : "done") : why);
    state_now = true;  // Home Assistant sees the result at once, and a refused value springs back
}

void json_string(char *out, size_t cap, size_t *n, const char *s) {
    auto put = [&](char c) {
        if (*n + 1 < cap) out[(*n)++] = c;
    };
    put('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            put('\\');
            put((char)c);
        } else if (c >= 0x20 && c < 0x7F) {
            put((char)c);
        }
    }
    put('"');
    out[*n < cap ? *n : cap - 1] = 0;
}

}  // namespace

void begin(const ha::Settings &s) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(ids.node, sizeof ids.node, "vebus_listener_%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(ids.version, sizeof ids.version, "built %s %s", __DATE__, __TIME__);
    gx::identity(mac, ids.version, gx_id);
    inbox = xQueueCreate(8, sizeof(Message *));
    cfg = s;
    snprintf(battery_input_topic,sizeof battery_input_topic,"%s/external_battery",cfg.base);
}

void apply(const ha::Settings &s) {
    lock();
    cfg = s;
    snprintf(battery_input_topic,sizeof battery_input_topic,"%s/external_battery",cfg.base);
    wifi_ready_at = 0;
}

void pause_for_settings() {
    settings_activity_ms = millis();
    if (settings_paused) return;
    settings_paused = true;
    lock();  // advertise offline, release the task, socket, outbox and queued requests
}

bool paused_for_settings() { return settings_paused; }

void finish_settings_if_idle(bool busy) {
    if (!settings_paused) return;
    if (busy) settings_activity_ms = millis();
    // Cover the next chunk, download or Apply without holding MQTT during an idle preview.
    else if (uint32_t(millis() - settings_activity_ms) >= 3000) settings_paused = false;
}

void station_lost() {
    lock(false);
}

void loop() {
    if (!inbox || settings_paused) return;
    if (!web::password_set() || !broker_login() || !local_network::broker(cfg.host)) {
        lock();
        return;
    }
    listener_battery_input_connection(up.load());
    const uint32_t ms = millis();
    if (!client && cfg.enabled && cfg.host[0]) {
        if (!web::mqtt_station_ready()) wifi_ready_at = 0;
        else if (!wifi_ready_at) wifi_ready_at = ms;
        else if (ms - wifi_ready_at >= WIFI_SETTLE_MS) { wifi_ready_at = ms; start(); }
    }
    Message *message;
    for (int budget = 0; budget < 8 && xQueueReceive(inbox, &message, 0); ++budget) {
        handle(*message);
        delete message;
    }
#ifdef BRAIN_ZERO_BLE
    if (rpc_pending) {
        if (serve_rpc(*rpc_pending)) {
            delete rpc_pending;
            rpc_pending = nullptr;
        } else if (client && up) {
            return;  // hold background publishing so the outbox drains for the reply
        }
    }
#endif
    if (!client || !up) return;
    if (announce.exchange(false)) {
        discovery_cursor = 0;
        discovery_at = ms - DISCOVERY_GAP_MS;
        snprintf(ids.url, sizeof ids.url, "http://%s/", WiFi.localIP().toString().c_str());
        state_now = true;
        gx_last_ms = ms - 5000;
#ifdef BRAIN_ZERO_BLE
        bms_last_ms=ms-uint32_t(cfg.interval_s)*1000u;
        solar_last_ms=ms-5000u;
#endif
    }
    if (esp_mqtt_client_get_outbox_size(client) >= OUTBOX_LIMIT) return;
    if ((state_now || ms - last_state_ms >= cfg.interval_s * 1000u) && ms - state_attempt_ms >= GX_GAP_MS) {
        state_attempt_ms = ms;
        if (publish_state()) { state_now = false; last_state_ms = ms; return; }
    }
    publish_discovery(ms);
    if (esp_mqtt_client_get_outbox_size(client) >= OUTBOX_LIMIT) return;
#ifdef BRAIN_ZERO_BLE
    publish_bms(ms);
    if (esp_mqtt_client_get_outbox_size(client) >= OUTBOX_LIMIT) return;
    publish_solar(ms);
    if (esp_mqtt_client_get_outbox_size(client) >= OUTBOX_LIMIT) return;
#endif
    gx_publish();
}

const char *battery_topic() { return battery_input_topic; }
#ifdef BRAIN_ZERO_BLE
void announce_batteries() { announce=true; }
void solar_changed() {
    solar_dirty=true;
    solar_last_ms=millis()-5000u;
    const int start=ha::entity_count()+battery_mqtt::entity_count();
    if (discovery_cursor<0 || discovery_cursor>start) discovery_cursor=start;
}
#endif

size_t status_json(char *out, size_t cap) {
    char error[112];
    portENTER_CRITICAL(&error_lock);
    memcpy(error, last_error, sizeof error);
    portEXIT_CRITICAL(&error_lock);
    const char *state = !cfg.enabled     ? "off"
                        : !cfg.host[0]   ? "no broker set"
                        : !local_network::broker(cfg.host) ? "Use a broker on your local network."
                        : !broker_login() ? "broker login missing"
                        : settings_paused ? "Paused for settings transfer"
                        : up             ? "connected"
                        : error[0]       ? "not connected"
                                         : "connecting";
    int k = snprintf(out, cap,
                     "{\"state\":\"%s\",\"broker\":\"%s:%u\",\"node\":\"%s\",\"state_topic\":\"%s/state\","
                     "\"status_topic\":\"%s/status\",\"command_topic\":\"%s/<key>/set\",\"published\":%lu,"
                     "\"commands\":%lu,\"refused\":%lu,\"discovery_remaining\":%d,\"error\":",
                     state, cfg.host, cfg.port, ids.node, cfg.base, cfg.base, cfg.base, (unsigned long)published,
                     (unsigned long)commands, (unsigned long)refused,
                     discovery_cursor < 0 ? 0 : ha::entity_count()
#ifdef BRAIN_ZERO_BLE
                     + battery_mqtt::entity_count() + smartsolar::entity_count()
#endif
                     - discovery_cursor);
    if (k < 0 || (size_t)k >= cap) return 0;
    size_t n = (size_t)k;
    json_string(out, cap, &n, up ? "" : error);
    const char *mid = ",\"last_command\":";
    for (const char *c = mid; *c && n + 1 < cap; c++) out[n++] = *c;
    json_string(out, cap, &n, last_command);
    if (n < cap) {
        int extra = snprintf(out + n, cap - n,
            ",\"victron_gx\":{\"installation_id\":\"%s\",\"read_only\":true,\"sensors\":%d,\"published\":%lu,\"read_requests\":%lu,\"refused_requests\":%lu,\"outbox_bytes\":%d}",
            gx_id.installation, gx::sensor_count(), (unsigned long)gx_published, (unsigned long)gx_reads, (unsigned long)gx_refused,
            client ? esp_mqtt_client_get_outbox_size(client) : 0);
        if (extra < 0 || size_t(extra) >= cap - n) return 0;
        n += extra;
    }
#ifdef BRAIN_ZERO_BLE
    if (n < cap) {
        int extra = snprintf(out + n, cap - n,
            ",\"rpc\":{\"answered\":%lu,\"deferred\":%lu,\"dropped_stale\":%lu,\"refused_busy\":%lu,"
            "\"reply_failed\":%lu,\"waiting\":%s}",
            (unsigned long)rpc_answered, (unsigned long)rpc_deferred, (unsigned long)rpc_stale,
            (unsigned long)rpc_busy, (unsigned long)rpc_reply_failed, rpc_pending ? "true" : "false");
        if (extra < 0 || size_t(extra) >= cap - n) return 0;
        n += extra;
    }
#endif
    if (n + 1 < cap) out[n++] = '}';
    out[n < cap ? n : cap - 1] = 0;
    return n;
}

}  // namespace mqtt_link
