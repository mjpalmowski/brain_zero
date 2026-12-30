// ESP-IDF, FreeRTOS, MQTT and radio declarations used by the files under test.
#pragma once
#include "host.h"

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
inline const char *esp_err_to_name(esp_err_t) { return "error"; }
inline int64_t esp_timer_get_time() { return int64_t(host::now_ms) * 1000; }
enum esp_reset_reason_t { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT,
                          ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
inline uint32_t esp_random() { static uint32_t n = 0; return ++n * 2654435761u; }
inline void esp_fill_random(void *out, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<uint8_t *>(out)[i] = uint8_t(esp_random() >> 13);
}
enum { ESP_MAC_WIFI_STA };
inline esp_err_t esp_read_mac(uint8_t *mac, int) { memset(mac, 0x42, 6); return 0; }

#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_DEFAULT 4
inline size_t heap_caps_get_free_size(uint32_t) { return 100000; }
inline size_t heap_caps_get_minimum_free_size(uint32_t) { return 90000; }
inline size_t heap_caps_get_largest_free_block(uint32_t) { return 80000; }
inline void *heap_caps_malloc(size_t n, uint32_t) { return malloc(n); }
inline void heap_caps_free(void *p) { free(p); }
struct multi_heap_info_t {
    size_t total_free_bytes, total_allocated_bytes, largest_free_block, minimum_free_bytes;
};
inline void heap_caps_get_info(multi_heap_info_t *out, uint32_t) {
    *out = multi_heap_info_t{100000, 100000, 80000, 90000};
}

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
typedef unsigned TickType_t;
typedef int BaseType_t;
#define pdTRUE 1
#define pdPASS pdTRUE
#define pdFALSE 0
#define pdMS_TO_TICKS(x) (x)
inline unsigned uxTaskGetStackHighWaterMark(void *) { return 4000; }
struct HostQueue {
    size_t width, depth;
    std::vector<std::vector<uint8_t>> items;
};
typedef HostQueue *QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t depth, size_t width) { return new HostQueue{width, depth, {}}; }
inline BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t) {
    if (q->items.size() >= q->depth) return pdFALSE;
    const auto *b = static_cast<const uint8_t *>(item);
    q->items.emplace_back(b, b + q->width);
    return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t) {
    if (q->items.empty()) return pdFALSE;
    memcpy(item, q->items.front().data(), q->width);
    q->items.erase(q->items.begin());
    return pdTRUE;
}
inline BaseType_t xQueueReset(QueueHandle_t q) { q->items.clear(); return pdTRUE; }

typedef const char *esp_event_base_t;
typedef void (*esp_event_handler_t)(void *, esp_event_base_t, int32_t, void *);
typedef void *esp_mqtt_client_handle_t;
enum esp_mqtt_event_id_t { MQTT_EVENT_ANY = -1, MQTT_EVENT_ERROR, MQTT_EVENT_CONNECTED, MQTT_EVENT_DISCONNECTED,
                           MQTT_EVENT_SUBSCRIBED, MQTT_EVENT_UNSUBSCRIBED, MQTT_EVENT_PUBLISHED, MQTT_EVENT_DATA };
enum { MQTT_ERROR_TYPE_NONE, MQTT_ERROR_TYPE_TCP_TRANSPORT, MQTT_ERROR_TYPE_CONNECTION_REFUSED };
enum { MQTT_CONNECTION_ACCEPTED, MQTT_CONNECTION_REFUSE_PROTOCOL, MQTT_CONNECTION_REFUSE_ID_REJECTED,
       MQTT_CONNECTION_REFUSE_SERVER_UNAVAILABLE, MQTT_CONNECTION_REFUSE_BAD_USERNAME,
       MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED };
#define MQTT_TRANSPORT_OVER_TCP 1
struct esp_mqtt_error_codes_t { int error_type, connect_return_code, esp_transport_sock_errno; };
struct esp_mqtt_event_t {
    esp_mqtt_client_handle_t client;
    char *data, *topic;
    int data_len, total_data_len, current_data_offset, topic_len;
    bool retain;
    esp_mqtt_error_codes_t *error_handle;
};
typedef esp_mqtt_event_t *esp_mqtt_event_handle_t;
struct esp_mqtt_client_config_t {
    const char *host, *client_id, *username, *password, *lwt_topic, *lwt_msg;
    uint32_t port;
    int lwt_qos, lwt_retain, keepalive, buffer_size, out_buffer_size, network_timeout_ms, reconnect_timeout_ms, task_stack;
    int transport;
};
inline esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *c) {
    ++host::mqtt.inits;
    host::mqtt.user = c->username ? c->username : "";
    host::mqtt.password = c->password ? c->password : "";
    return &host::mqtt;
}
inline esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t, esp_mqtt_event_id_t, esp_event_handler_t f, void *) {
    host::mqtt.event = f;
    return 0;
}
inline esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t) { ++host::mqtt.starts; host::mqtt.running = true; return 0; }
inline esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t) { ++host::mqtt.stops; host::mqtt.running = false; return 0; }
inline esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t) { return 0; }
inline int esp_mqtt_client_subscribe(esp_mqtt_client_handle_t, const char *, int) { return 1; }
inline int esp_mqtt_client_publish(esp_mqtt_client_handle_t, const char *, const char *, int, int, int) { return 1; }
inline int esp_mqtt_client_enqueue(esp_mqtt_client_handle_t, const char *, const char *, int, int, int, bool) {
    return int(++host::mqtt.enqueued);
}
inline int esp_mqtt_client_get_outbox_size(esp_mqtt_client_handle_t) { return 0; }

enum esp_partition_type_t { ESP_PARTITION_TYPE_APP, ESP_PARTITION_TYPE_DATA };
enum esp_partition_subtype_t { ESP_PARTITION_SUBTYPE_DATA_OTA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP = 3,
                               ESP_PARTITION_SUBTYPE_DATA_SPIFFS = 0x82 };
struct esp_partition_t { std::vector<uint8_t> *bytes; uint32_t size; };
inline const esp_partition_t *esp_partition_find_first(esp_partition_type_t, esp_partition_subtype_t s, const char *) {
    static esp_partition_t data, dump;
    data = esp_partition_t{&host::spiffs, uint32_t(host::spiffs.size())};
    dump = esp_partition_t{&host::coredump, uint32_t(host::coredump.size())};
    return s == ESP_PARTITION_SUBTYPE_DATA_SPIFFS ? &data : s == ESP_PARTITION_SUBTYPE_DATA_COREDUMP ? &dump : nullptr;
}
inline esp_err_t esp_partition_read(const esp_partition_t *p, size_t at, void *out, size_t n) {
    if (at + n > p->bytes->size()) return ESP_FAIL;
    memcpy(out, p->bytes->data() + at, n);
    return ESP_OK;
}
inline esp_err_t esp_partition_write(const esp_partition_t *p, size_t at, const void *in, size_t n) {
    if (at + n > p->bytes->size()) return ESP_FAIL;
    for (size_t i = 0; i < n; ++i) (*p->bytes)[at + i] &= static_cast<const uint8_t *>(in)[i];
    return ESP_OK;
}
inline esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t at, size_t n) {
    if (at % 4096 || n % 4096 || at + n > p->bytes->size()) return ESP_FAIL;
    if (p->bytes == &host::coredump && host::dump_erase_fails) return ESP_FAIL;
    std::fill(p->bytes->begin() + at, p->bytes->begin() + at + n, uint8_t(0xff));
    return ESP_OK;
}
inline esp_err_t nvs_flash_erase() { host::nvs.clear(); return ESP_OK; }
inline esp_err_t nvs_flash_init() { return ESP_OK; }

struct mbedtls_md_info_t { int type; };
struct mbedtls_md_context_t { int unused; };
enum mbedtls_md_type_t { MBEDTLS_MD_SHA256 };
inline const mbedtls_md_info_t *mbedtls_md_info_from_type(mbedtls_md_type_t) { static mbedtls_md_info_t i = {0}; return &i; }
inline void mbedtls_md_init(mbedtls_md_context_t *) {}
inline void mbedtls_md_free(mbedtls_md_context_t *) {}
inline int mbedtls_md_setup(mbedtls_md_context_t *, const mbedtls_md_info_t *, int) { return 0; }
// Not cryptographic: the test needs equal input to give equal output and different input to differ.
inline void host_digest(const uint8_t *a, size_t an, const uint8_t *b, size_t bn, uint8_t *out, size_t n) {
    for (size_t k = 0; k < n; ++k) {
        uint32_t h = 2166136261u + uint32_t(k) * 7919u;
        for (size_t i = 0; i < an; ++i) h = (h ^ a[i]) * 16777619u;
        h = (h ^ 0xff) * 16777619u;
        for (size_t i = 0; i < bn; ++i) h = (h ^ b[i]) * 16777619u;
        out[k] = uint8_t(h >> 11) | 1;
    }
}
inline int mbedtls_pkcs5_pbkdf2_hmac(mbedtls_md_context_t *, const unsigned char *p, size_t pn, const unsigned char *s,
                                     size_t sn, unsigned, uint32_t n, unsigned char *out) {
    host_digest(p, pn, s, sn, out, n);
    return 0;
}
inline int mbedtls_md(const mbedtls_md_info_t *, const unsigned char *in, size_t n, unsigned char *out) {
    host_digest(in, n, nullptr, 0, out, 32);
    return 0;
}
int mbedtls_base64_encode(unsigned char *, size_t, size_t *, const unsigned char *, size_t);
int mbedtls_base64_decode(unsigned char *, size_t, size_t *, const unsigned char *, size_t);

enum wl_status_t { WL_IDLE_STATUS, WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA };
#define WIFI_OFF WIFI_MODE_NULL
#define WIFI_STA WIFI_MODE_STA
#define WIFI_AP WIFI_MODE_AP
#define WIFI_AP_STA WIFI_MODE_APSTA
#define WIFI_SCAN_RUNNING -1
enum wifi_phy_mode_t { WIFI_PHY_MODE_HT20 = 3, WIFI_PHY_MODE_HT40 };
extern "C" esp_err_t __wrap_esp_wifi_start();
enum wifi_ps_type_t { WIFI_PS_NONE, WIFI_PS_MIN_MODEM };
enum wifi_interface_t { WIFI_IF_STA, WIFI_IF_AP };
enum { WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK = 3, WIFI_CIPHER_TYPE_CCMP = 4, WIFI_COUNTRY_POLICY_MANUAL = 1 };
struct wifi_config_t {
    struct { uint8_t ssid[32], password[64], ssid_len, channel, max_connection; int authmode, pairwise_cipher, beacon_interval; } ap;
};
struct wifi_country_t { char cc[3]; uint8_t schan, nchan; int8_t max_tx_power; int policy; };
inline wifi_config_t &host_ap_config() { static wifi_config_t c = {}; return c; }
inline esp_err_t esp_wifi_set_config(int iface, const wifi_config_t *c) {
    if (iface == WIFI_IF_AP) {
        host_ap_config() = *c;
        if (host::radio_fault == "ap-config-open") host_ap_config().ap.authmode = WIFI_AUTH_OPEN;
        if (host::radio_fault == "ap-key-ignored") host_ap_config().ap.password[0] = 0;
    }
    return ESP_OK;
}
inline esp_err_t esp_wifi_get_config(int, wifi_config_t *c) { *c = host_ap_config(); return ESP_OK; }
inline wifi_country_t &host_country_config() { static wifi_country_t c = {}; return c; }
inline esp_err_t esp_wifi_get_country(wifi_country_t *c) { *c = host_country_config(); return ESP_OK; }
inline esp_err_t esp_wifi_set_country(const wifi_country_t *c) {
    if (host::radio_fault == "country-fails") return ESP_FAIL;
    if (host::radio_fault != "ap-country-ignored") host_country_config() = *c;
    host_country_config().max_tx_power = 20; // read-only SDK field; setter cannot change the TX cap
    host::country = c->cc; return ESP_OK;
}
enum wifi_bandwidth_t { WIFI_BW_HT20 = 1, WIFI_BW_HT40 };
inline int &host_ap_width() { static int w = WIFI_BW_HT40; return w; }
#define WIFI_PROTOCOL_11B 1
#define WIFI_PROTOCOL_11G 2
#define WIFI_PROTOCOL_11N 4
#define WIFI_REASON_ASSOC_LEAVE 8
enum WiFiEvent_t { ARDUINO_EVENT_WIFI_STA_CONNECTED, ARDUINO_EVENT_WIFI_STA_DISCONNECTED,
                   ARDUINO_EVENT_WIFI_STA_GOT_IP, ARDUINO_EVENT_WIFI_STA_LOST_IP };
struct WiFiEventInfo_t {
    struct { uint8_t reason, bssid[6]; } wifi_sta_disconnected;
    struct { uint8_t channel, authmode, bssid[6]; } wifi_sta_connected;
};
struct wifi_ap_record_t {
    uint8_t bssid[6], ssid[33], primary;
    int second, rssi, authmode;
    uint32_t phy_11b : 1, phy_11g : 1, phy_11n : 1, phy_lr : 1;
};
inline esp_err_t esp_wifi_set_max_tx_power(int8_t v) {
    if (host::radio_fails || !host::radio_started) return ESP_FAIL;
    if (host::radio_fault != "power-ignored") host::tx_qdbm = v;
    return 0;
}
inline esp_err_t esp_wifi_get_max_tx_power(int8_t *p) { *p = int8_t(host::tx_qdbm); return 0; }
inline esp_err_t esp_wifi_set_country_code(const char *c, bool follow_ap) {
    if (host::radio_fault == "country-fails") return ESP_FAIL;
    if (host::radio_fault != "ap-country-ignored") {
        auto &country = host_country_config(); memcpy(country.cc, "DE", 3);
        country.schan = 1; country.nchan = 13; country.policy = WIFI_COUNTRY_POLICY_MANUAL;
        country.max_tx_power = 20;
    }
    host::country = follow_ap ? "follows the access point" : c;
    host::tx_qdbm = 80;  // the SDK default
    return 0;
}
inline esp_err_t esp_wifi_get_protocol(int, uint8_t *p) { *p = 0; return 0; }
inline esp_err_t esp_wifi_set_protocol(int, uint8_t) { return 0; }
inline esp_err_t esp_wifi_set_mode(wifi_mode_t m) {
    if (m == WIFI_MODE_APSTA && host::radio_started && host::tx_qdbm > 60) return ESP_FAIL;
    host::mode = m; return ESP_OK;
}
inline esp_err_t esp_wifi_get_mode(wifi_mode_t *p) { *p = wifi_mode_t(host::mode); return 0; }
inline esp_err_t esp_wifi_get_bandwidth(int iface, wifi_bandwidth_t *p) {
    if (host::radio_fault == "width-unreadable") return ESP_FAIL;
    *p = wifi_bandwidth_t(iface == WIFI_IF_AP ? host_ap_width() : host::width);
    return 0;
}
inline esp_err_t esp_wifi_set_bandwidth(int iface, wifi_bandwidth_t v) {
    if (host::radio_fault == "width-fails") return ESP_FAIL;
    if (host::radio_started) host::width_changed_live = true;
    if (iface == WIFI_IF_AP) { if (host::radio_fault != "ap-width-ignored") host_ap_width() = v; }
    else if (host::radio_fault != "width-ignored") host::width = v;
    return 0;
}
inline esp_err_t esp_wifi_stop() { host::radio_started = false; return 0; }
inline esp_err_t esp_wifi_sta_get_negotiated_phymode(wifi_phy_mode_t *p) { *p = WIFI_PHY_MODE_HT20; return 0; }
inline esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *) { return ESP_FAIL; }
struct HostWiFi {
    template <class T> void onEvent(T) {}
    void persistent(bool) {}
    void setHostname(const char *) {}
    wifi_mode_t getMode() const { return static_cast<wifi_mode_t>(host::mode); }
    bool mode(wifi_mode_t m) {  // as Arduino: switching off deinitialises, so the driver forgets every limit
        if (m == WIFI_MODE_NULL) {
            host::ap_active = false;
            host::mode = m;
            host::radio_started = false;
            host::width = WIFI_BW_HT40; host_ap_width() = WIFI_BW_HT40;
            host::tx_qdbm = 80;
            host::country.clear();
            return true;
        }
        if (host::radio_started && host::mode == m) return true;
        host::mode = m;
        return __wrap_esp_wifi_start() == ESP_OK;
    }
    void setSleep(wifi_ps_type_t) {}
    void setSleep(bool) {}
    void setAutoReconnect(bool) {}
    void begin(const char *ssid, const char *) {
        if (!mode(host::ap_active ? WIFI_MODE_APSTA : WIFI_MODE_STA)) return;
        host::joined_width = host::width;
        host::joined_qdbm = host::tx_qdbm;
        ++host::joins;
        host::joined = ssid;
    }
    bool disconnect(bool = false, bool = false) { return true; }
    bool softAP(const char *, const char *, int, bool, int) { host::ap_active = true; return true; }
    bool softAPdisconnect(bool) { host::ap_active = false; host::mode = WIFI_MODE_STA; return true; }
    IPAddress softAPIP() const { return IPAddress(192,168,4,1); }
    int scanComplete() { return -2; }
    int scanNetworks(bool) { return -1; }
    void scanDelete() {}
    String SSID(int) const { return "testnet"; }
    int RSSI(int) const { return -50; }
    int encryptionType(int) const { return WIFI_AUTH_WPA2_PSK; }
    wl_status_t status() const { return host::wifi_up ? WL_CONNECTED : WL_DISCONNECTED; }
    IPAddress localIP() const { return IPAddress(host::sta_ip); }
    IPAddress subnetMask() const { return IPAddress(255,255,255,0); }
    IPAddress gatewayIP() const { return IPAddress(192, 168, 4, 1); }
    String SSID() const { return "testnet"; }
    String BSSIDstr() const { return "00:00:00:00:00:00"; }
    uint8_t *macAddress(uint8_t *out) const { memset(out, 0, 6); out[5] = 1; return out; }
    String macAddress() const { return "00:00:00:00:00:01"; }
    int RSSI() const { return -50; }
    int channel() const { return 6; }
};
extern HostWiFi WiFi;

#define ESP_IPADDR_TYPE_V4 0
typedef struct {
    union { struct { uint32_t addr; } ip4; } u_addr;
    uint8_t type;
} esp_ip_addr_t;
struct mdns_ip_addr_t { esp_ip_addr_t addr; mdns_ip_addr_t *next; };
typedef esp_ip_addr_t ip_addr_t;
#define ip_addr_set_ip4_u32(to, v) ((to)->u_addr.ip4.addr = (v), (to)->type = ESP_IPADDR_TYPE_V4)
namespace host {
extern std::map<std::string, uint32_t> mdns_hosts;
extern std::string discovery_target;
extern bool fail_discovery_once;
}
inline bool mdns_hostname_exists(const char *name) { return host::mdns_hosts.count(name) != 0; }
inline bool mdns_service_exists(const char *, const char *, const char *name) { return host::discovery_target == name; }
inline esp_err_t mdns_service_add_for_host(const char *instance, const char *service, const char *proto,
                                          const char *name, uint16_t port, void *, size_t) {
    if (host::fail_discovery_once) { host::fail_discovery_once = false; return ESP_FAIL; }
    if (!mdns_hostname_exists(name) || strcmp(instance, "brain-zero") || strcmp(service, "_brain-zero") ||
        strcmp(proto, "_tcp") || port != 80) return ESP_FAIL;
    host::discovery_target = name;
    return ESP_OK;
}
inline esp_err_t mdns_delegate_hostname_add(const char *name, const mdns_ip_addr_t *ip) {
    host::mdns_hosts[name] = ip->addr.u_addr.ip4.addr;
    return ESP_OK;
}
inline esp_err_t mdns_delegate_hostname_remove(const char *name) {
    host::mdns_hosts.erase(name);
    if (host::discovery_target == name) host::discovery_target.clear();
    return ESP_OK;
}
struct HostMdns {
    bool begin(const char *) { return true; }
    void addService(const char *, const char *, int) {}
};
extern HostMdns MDNS;

typedef void *esp_ping_handle_t;
enum esp_ping_profile_t { ESP_PING_PROF_SEQNO, ESP_PING_PROF_REPLY };
struct esp_ping_config_t {
    uint32_t count, interval_ms, timeout_ms, data_size, tos, interface;
    ip_addr_t target_addr;
    uint32_t task_stack_size, task_prio;
};
struct esp_ping_callbacks_t {
    void *cb_args;
    void (*on_ping_success)(esp_ping_handle_t, void *);
    void (*on_ping_timeout)(esp_ping_handle_t, void *);
    void (*on_ping_end)(esp_ping_handle_t, void *);
};
#define ESP_PING_DEFAULT_CONFIG() esp_ping_config_t()
inline esp_err_t esp_ping_new_session(const esp_ping_config_t *, const esp_ping_callbacks_t *, esp_ping_handle_t *) { return ESP_FAIL; }
inline esp_err_t esp_ping_start(esp_ping_handle_t) { return ESP_FAIL; }
inline esp_err_t esp_ping_delete_session(esp_ping_handle_t) { return 0; }
inline esp_err_t esp_ping_get_profile(esp_ping_handle_t, esp_ping_profile_t, void *, uint32_t) { return ESP_FAIL; }
