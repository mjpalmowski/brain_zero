// The Remote Console password is mandatory (Decision (EU) 2025/138: the user must not be allowed not
// to set and use a password). Drives the real web.cpp, console_auth.cpp, mcp_server.cpp and
// mqtt_link.cpp through a fake WebServer and MQTT client. Build and run: web_auth_check.py.
//
// Functions outside those files are generated stubs that jump back here. Reaching one means a
// request got past the password check, so it counts as "handler ran".
#include "WebServer.h"
#include "platform.h"

#include "device_settings.h"
#include "web.h"
#include "console_auth.h"
#include "mqtt_link.h"
#include "factory_data.h"
#include "firmware_ota.h"
#include "firmware_release_job.h"
#include "security_log.h"
#include "restart_trigger.h"

#include <setjmp.h>

time_t auth_utc = 1800000000;
namespace host {
uint32_t now_ms = 100000;
bool wifi_up = true;
std::map<std::string, uint32_t> mdns_hosts;
std::string discovery_target;
bool fail_discovery_once = false;
std::map<std::string, std::vector<uint8_t>> nvs;
bool nvs_fails = false;
uint32_t remote_ip = 192 | 168 << 8 | 4 << 16 | 50u << 24;
bool radio_fails = false;
bool ap_active = false;
uint32_t local_ip = 192 | 168 << 8 | 4 << 16 | 20u << 24;
uint32_t sta_ip = 192 | 168 << 8 | 4 << 16 | 20u << 24;
std::string radio_fault;
bool radio_started = false, width_changed_live = false;
int width = WIFI_BW_HT40, mode = 0, width_at_start = 0, joined_width = 0, joined_qdbm = 0;
int tx_qdbm = 80;
std::string country;
unsigned joins = 0;
std::string joined;
std::vector<uint8_t> spiffs(0x180000, 0xff), coredump(0x10000, 0xff);
bool dump_erase_fails = false;
Mqtt mqtt;
}
extern "C" esp_err_t __real_esp_wifi_start() {
    if (host::radio_fault == "start-fails") return ESP_FAIL;
    host::radio_started = true;
    host::width_at_start = host::width;
    if (host::radio_fault == "width-reverts") host::width = WIFI_BW_HT40;
    return 0;
}
HostSerial Serial, Serial0;
HostEsp ESP;
HostWiFi WiFi;
HostMdns MDNS;
WebServer *WebServer::instance = nullptr;

namespace {
jmp_buf back;
bool catching = false;
unsigned checks = 0, failures = 0;
unsigned battery_messages = 0, inverter_commands = 0, mqtt_saves = 0, restarts = 0;
bool restart_busy = false;
}

extern "C" {
const char *harness_stub = "";
}

extern "C" void harness_unexpected() {
    if (catching) longjmp(back, 1);
    fprintf(stderr, "%s: ", harness_stub);
    fprintf(stderr, "a stub was called outside a guarded call\n");
    exit(2);
}

// The few outside functions whose behaviour the test observes.
bool listener_battery_input_message(const char *, size_t, bool, int64_t, const char **) {
    ++battery_messages;
    return true;
}
void listener_battery_input_connection(bool) {}
const char *listener_time_zone(bool &manual) { manual = false; return "Europe/London"; }
restart_trigger::Cause requested_restart = restart_trigger::Cause::NONE;
void listener_cancel_manual_restart() { requested_restart = restart_trigger::Cause::NONE; }
bool listener_restart(restart_trigger::Cause cause, char *why, size_t cap) {
    if (restart_busy) {
        snprintf(why, cap, "busy");
        return false;
    }
    requested_restart = cause;
    ++restarts;
    return true;
}
namespace firmware_ota {
Status status() { Status s{}; s.max_bytes = 3342336; return s; }
#ifdef BRAIN_ZERO_BLE
bool authorized(const char *) { return true; }  // so that the test reaches the update check itself
#endif
}
#ifdef BRAIN_ZERO_BLE
const char *listener_firmware_release_check() { return "reached maintenance check"; }
const char *listener_firmware_release_stage(const char *tag) { return strcmp(tag, "firmware-20991231.1") ? "wrong tag" : "firmware-20991231.1"; }
#endif
#ifdef BRAIN_ZERO_INSTALLER
#include "installer_ble.h"
#include "firmware_maintenance.h"
namespace installer_ble {
bool available = true;
unsigned closed = 0;
void begin(Preferences &, bool) {}
bool selected() { return false; }
bool can_invite() { return available; }
bool phone_slots_full() { return false; }
void close_invitation() { ++closed; }
void poll(bool) {}
bool nearby_pending = true;
void nearby_status(char *out,size_t size){snprintf(out,size,nearby_pending?"{\"pending\":true}":"{\"pending\":false}");}
bool nearby_matches(const String &id){return nearby_pending && id=="abcdef12";}
bool decide_nearby(const String &id,bool){if(!nearby_matches(id))return false;nearby_pending=false;return true;}
}
namespace firmware_maintenance {
State &state() { static State test; return test; }
bool State::active() const { return false; }
}
#endif
namespace firmware_release_job {
bool busy() { return false; }
void poll(const char *(*)()) {}
}
#ifdef BRAIN_ZERO_BLE
#include "smartsolar.h"
#include "smartsolar_ble.h"
namespace smartsolar {
Summary summary() { return {}; }
bool set_scheduled(Preferences &,bool) { return true; }
void begin(Preferences &) {}
unsigned enabled_mask() { return 0; }
size_t state_json(char *out,size_t cap,bool) { return snprintf(out,cap,"{}"); }
const char *configure(Preferences &,unsigned,bool,const char *,const char *) { return nullptr; }
}
#endif
namespace battery_ble {
bool radio_requires_sleep() { return false; }
}
bool listener_inverter_command(const char *, const char *, char *, size_t) {
    ++inverter_commands;
    return true;
}
void listener_mqtt(ha::Settings &out) { out = ha::Settings(); }
bool listener_mqtt_set(const ha::Settings &, char *, size_t) {
    ++mqtt_saves;
    return true;
}
void listener_battery_input(external_battery::View &out) { out = external_battery::View(); }

namespace {

void check(bool ok, const std::string &what) {
    ++checks;
    if (ok) return;
    ++failures;
    printf("FAIL %s\n", what.c_str());
}

const char LOCAL[] = "brain-zero.local";
const char PASSWORD[] = "correct horse battery staple";
const char SECOND[] = "a second, different password";
typedef std::map<std::string, std::string> Fields;

struct Result {
    int code = 0;
    bool ran = false;         // a stubbed application function was reached
    bool upload_ran = false;  // ... from the upload handler
    std::string body;
    std::map<std::string, std::string> headers;
    std::vector<std::string> cookies;
    std::string remembered() const {
        for (const auto &line : cookies)
            if (line.find("bz_remember=") == 0) return line.substr(0, line.find(';'));
        return "";
    }
    std::string location() const { const auto i = headers.find("Location"); return i == headers.end() ? "" : i->second; }
    std::string cookie() const {
        const auto i = headers.find("Set-Cookie");
        return i == headers.end() ? "" : i->second.substr(0, i->second.find(';'));
    }
};

template <class F> bool guarded(F f) {
    if (setjmp(back)) {
        catching = false;
        return true;
    }
    catching = true;
    f();
    catching = false;
    return false;
}

Result request(HTTPMethod method, const std::string &path, const Fields &args = Fields(),
               const Fields &headers = Fields(), const std::string &hostname = LOCAL, bool upload = false) {
    WebServer &s = *WebServer::instance;
    s.request_method = method;
    s.request_uri = path;
    s.request_args = args;
    s.request_headers = headers;
    s.request_host = hostname;
    s.reply = WebServer::Reply();
    Result r;
    const WebServer::Route *route = nullptr;
    for (const auto &candidate : s.routes) {
        if (candidate.path == path && (candidate.method == HTTP_ANY || candidate.method == method)) {
            route = &candidate;
            break;
        }
    }
    if (!route) {
        r.code = 404;
        return r;
    }
    if (upload && route->upload && method == HTTP_POST) {
        s.current_upload = HTTPUpload();
        s.current_upload.filename = "settings.rvsc";
        const unsigned reads = s.upload_reads;
        const bool reached = guarded([&] { route->upload(); });
        r.upload_ran = reached || s.upload_reads != reads;
    }
    r.ran = guarded([&] { route->main(); });
    r.code = s.reply.code;
    r.body = s.reply.body;
    r.headers = s.reply.headers;
    r.cookies = s.reply.cookies;
    return r;
}

Result post(const std::string &path, const Fields &args = Fields(), const std::string &cookie = "") {
    Fields h;
    h["Origin"] = std::string("http://") + LOCAL;
    if (!cookie.empty()) h["Cookie"] = cookie;
    return request(HTTP_POST, path, args, h);
}
Result get(const std::string &path, const std::string &cookie = "") {
    Fields h;
    if (!cookie.empty()) h["Cookie"] = cookie;
    return request(HTTP_GET, path, Fields(), h);
}
bool contains(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }
std::string token_in(const std::string &body) {
    const auto at = body.find("\"token\":\"");
    return at == std::string::npos ? "" : body.substr(at + 9, 64);
}
struct From {  // a request from another address, for as long as this lives
    uint32_t before;
    From(uint32_t ip) : before(host::remote_ip) { host::remote_ip = ip; }
    ~From() { host::remote_ip = before; }
};
const uint32_t OUTSIDE = 203 | 0 << 8 | 113 << 16 | 9u << 24;  // 203.0.113.9
bool gate() {
    bool open = false;
    const bool ran = guarded([&] { open = WebServer::instance->upload_gate(); });
    return open || ran;
}
bool refused(const Result &r) { return !r.ran && !r.upload_ran && (r.code == 401 || r.code == 403 || r.code == 303); }

// Everything that may answer without a password. A new public route must be added here on purpose.
bool is_public(const std::string &path) {
    static const char *const PATHS[] = {
        "/brand/brain-zero.svg", "/brand/brain-zero-dark.svg", "/brand/brain-zero-icon.svg", "/brand/brand.css",
        "/ui/settings.css", "/ui/language.js", "/ui/translate.js", "/login", "/logout", "/login/logout", "/setup", "/api/onboarding"};
    for (const char *p : PATHS)
        if (path == p) return true;
    return false;
}

// Every registered route, every way a client without a session might ask.
void nothing_private_answers(const char *state, const Fields &credentials) {
    const std::vector<WebServer::Route> routes = WebServer::instance->routes;
    unsigned privates = 0;
    for (const auto &route : routes) {
        if (is_public(route.path)) continue;
        ++privates;
        std::vector<HTTPMethod> methods;
        if (route.method == HTTP_ANY) methods = {HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE, HTTP_OPTIONS};
        else methods = {route.method};
        for (const auto method : methods) {
            for (int kind = 0; kind < 6; ++kind) {
                const From from(kind == 5 ? OUTSIDE : host::remote_ip);
                Fields h = credentials;
                std::string hostname = LOCAL;
                if (kind == 1) h["Origin"] = std::string("http://") + LOCAL;  // the controller's own page
                if (kind == 2) hostname = "192.168.4.20";                     // a script using the IP
                if (kind == 3) hostname = "evil.example";                     // DNS rebinding
                if (kind == 4) h["Sec-Fetch-Site"] = "cross-site";
                const Result r = request(method, route.path, Fields(), h, hostname, true);
                char what[200];
                snprintf(what, sizeof what, "%s: %s method %d, client %d got through (HTTP %d%s%s)", state,
                         route.path.c_str(), int(method), kind, r.code, r.ran ? ", handler ran" : "",
                         r.upload_ran ? ", upload ran" : "");
                // Discovery is opt-in. Its three public metadata endpoints
                // must be absent by default, including on a claimed device.
                const bool discovery = route.path == "/gui-v2" || route.path == "/gui-v2/" ||
                    route.path == "/com.victronenergy.ccgx.42:42:42:42:42:42.xml";
                check(discovery ? (r.code == 404 && !r.ran && !r.upload_ran) : refused(r), what);
            }
        }
    }
    check(privates > 45, std::string(state) + ": the route list looks incomplete");
}

ha::Settings broker(const char *user, const char *password) {
    ha::Settings m;
    m.enabled = true;
    snprintf(m.host, sizeof m.host, "broker.local");
    snprintf(m.user, sizeof m.user, "%s", user);
    snprintf(m.password, sizeof m.password, "%s", password);
    return m;
}

void mqtt_settle() {
    // The earlier signed-in upload test pauses MQTT. Mirror main.cpp once
    // the simulated file transfer is idle, including its three-second grace.
    for (int i = 0; i < 6; ++i) {
        host::now_ms += 1000;
        mqtt_link::finish_settings_if_idle(false);
        guarded([] { mqtt_link::loop(); });
    }
}

void mqtt_deliver(const char *topic, const char *payload, bool retained = false) {
    if (!host::mqtt.event) return;
    esp_mqtt_event_t e = esp_mqtt_event_t();
    e.client = &host::mqtt;
    e.topic = const_cast<char *>(topic);
    e.topic_len = int(strlen(topic));
    e.data = const_cast<char *>(payload);
    e.data_len = e.total_data_len = int(strlen(payload));
    e.retain = retained;
    host::mqtt.event(nullptr, "", MQTT_EVENT_DATA, &e);
}

void store_wifi() {
    device_settings::Network saved;
    strcpy(saved.ssid, "testnet");
    strcpy(saved.password, "not-a-real-network");
    const auto *b = reinterpret_cast<const uint8_t *>(&saved);
    host::nvs["brain-ui/wifi"].assign(b, b + sizeof saved);
}

void factory_state() {
    const Fields nobody;

    check(host::country == "DE", "channels follow EU rules, not the access point");
    check(host::tx_qdbm == 60 && host::joins == 1, "transmit power is limited before joining");
    check(host::width_at_start == WIFI_BW_HT20 && !host::width_changed_live, "20 MHz is set before the radio starts");
    check(host::joined_width == WIFI_BW_HT20 && host::joined_qdbm == 60, "both limits hold at the moment of joining");
    {
        const From from(OUTSIDE);
        check(post("/setup", {{"password", PASSWORD}}).code == 403, "setup refuses a client outside the local network");
    }
    get("/");
    check(!gate(), "no upload body is read before a password exists");
    Result r = get("/");
    check(!r.ran && r.code == 303 && r.location() == "/setup", "a new device sends the dashboard to /setup");
    check(get("/firmware").location() == "/setup?next=/firmware", "setup leads back to the page that was asked for");
    r = get("/login");
    check(r.code == 303 && r.location() == "/setup", "/login leads to /setup until a password exists");
    r = get("/setup");
    check(r.code == 200 && contains(r.body, "name=\"password\""), "/setup serves the password form");
    r = get("/api/ess");
    check(!r.ran && r.code == 401 && contains(r.body, "password"), "the API says that a password is needed");
    r = post("/login", {{"password", ""}});
    check(r.code != 200 && r.cookie().empty(), "an empty login is not a login");
    r = post("/login", {{"password", PASSWORD}});
    check(r.code != 200 && r.cookie().empty(), "nobody can sign in before setup");
    r = post("/api/device/token", {{"current", ""}});
    check(refused(r) && token_in(r.body).empty(), "no API token before setup");

    nothing_private_answers("no password", nobody);
    Fields forged;
    forged["Cookie"] = "bz_session=" + std::string(64, '0');
    forged["Authorization"] = "Bearer " + std::string(64, '0');
    nothing_private_answers("no password, forged credentials", forged);
}

void mqtt_before_setup() {
    const unsigned starts = host::mqtt.starts;
    mqtt_link::apply(broker("ha", "broker secret"));
    mqtt_settle();
    check(host::mqtt.starts == starts && !host::mqtt.running, "MQTT stays off until a console password exists");
}

std::string setup() {
    check(post("/setup", {{"password", ""}}).code != 200, "setup cannot be skipped with an empty password");
    check(post("/setup").code != 200, "setup cannot be skipped with no password");
    check(post("/setup", {{"password", "elevenchars"}}).code != 200, "setup refuses 11 bytes");
    check(post("/setup", {{"password", std::string(65, 'x')}}).code != 200, "setup refuses 65 bytes");
    check(post("/setup", {{"password", std::string("twelve bytes\0hidden", 19)}}).code != 200, "setup refuses a NUL");

    Fields h;
    h["Origin"] = "http://evil.example";
    check(request(HTTP_POST, "/setup", {{"password", PASSWORD}}, h).code == 403, "setup refuses another origin");
    h["Origin"] = "null";
    check(request(HTTP_POST, "/setup", {{"password", PASSWORD}}, h).code == 403, "setup refuses an opaque origin");
    h.clear();
    h["Sec-Fetch-Site"] = "cross-site";
    check(request(HTTP_POST, "/setup", {{"password", PASSWORD}}, h).code == 403, "setup refuses cross-site posts");
    check(request(HTTP_POST, "/setup", {{"password", PASSWORD}}, Fields(), "evil.example").code == 403,
          "setup refuses a rebound host");

    host::nvs_fails = true;
    check(post("/setup", {{"password", PASSWORD}}).code == 500, "a failed save is reported");
    host::nvs_fails = false;
    check(get("/api/device").code == 401, "a failed save leaves the console locked");

    const Result r = post("/setup", {{"password", PASSWORD}});
    check(r.code == 200 && !r.cookie().empty(), "setup saves the password and signs in");
    return r.cookie();
}

void uploads_run_when_signed_in(const std::string &cookie) {
    const std::vector<WebServer::Route> routes = WebServer::instance->routes;
    unsigned seen = 0;
    Fields h;
    h["Origin"] = std::string("http://") + LOCAL;
    h["Cookie"] = cookie;
    for (const auto &route : routes) {
        if (!route.upload) continue;
        ++seen;
        check(request(HTTP_POST, route.path, Fields(), h, LOCAL, true).upload_ran,
              "a signed-in upload is seen to run: " + route.path);
    }
    check(seen > 0, "no upload route was found");
}

void configured(std::string cookie) {
    uploads_run_when_signed_in(cookie);
#ifdef BRAIN_ZERO_BLE
    const Result check_update = post("/api/firmware/release/check", {}, cookie);
    check(check_update.code == 409 && contains(check_update.body, "reached maintenance check"),
          "the signed-in Bluetooth build uses the maintenance-aware public release check");
    const Result stage_update = post("/api/firmware/release/stage", {{"tag", "firmware-20991231.1"}}, cookie);
    check(stage_update.code == 409 && contains(stage_update.body, "firmware-20991231.1"),
          "the public release selection reaches the maintenance-aware stage handler");
#endif
    get("/api/ess", cookie);
    check(gate(), "a session may send an upload body");
    get("/api/ess");
    check(!gate(), "no session, no upload body");
    {
        const From from(OUTSIDE);
        check(refused(get("/settings", cookie)), "even a session is refused from outside the local network");
        check(post("/login", {{"password", PASSWORD}}).code == 403, "no sign-in from outside the local network");
    }
    check(get("/firmware").location() == "/login?next=/firmware", "sign-in leads back to Keep on /firmware");
    check(get("/settings", cookie).code == 200, "a session opens Settings");
    const auto admin = get("/user-admin", cookie);
    const auto system = get("/system", cookie);
    const auto charger = get("/charger", cookie);
    const auto inverter = get("/inverter", cookie);
    const auto template_contains = [&](const char *id, const char *marker) {
        const size_t start = system.body.find(std::string("<template id=\"") + id + "-template\">");
        if (start == std::string::npos) return false;
        const size_t end = system.body.find("</template>", start);
        return end != std::string::npos && system.body.find(marker, start) < end;
    };
    check(contains(system.body, "id=\"wifi\"") && system.body == get("/settings", cookie).body,
          "old Settings bookmarks open the shared console");
    check(admin.body == system.body && template_contains("user-admin", "id=\"password\"") &&
          !template_contains("system", "id=\"password\""), "password controls mount only in User Admin");
    check(charger.body == inverter.body && template_contains("charger", "id=\"charger-form\"") &&
          !template_contains("inverter", "id=\"charger-form\""), "charger settings mount only in Charger");
    Result r = get("/api/ess", cookie);
    check(r.ran || r.code == 200, "a session reaches the control API");
    r = get("/api/device", cookie);
    check(r.ran || (r.code == 200 && contains(r.body, "\"password_enabled\":true")), "a session reads the device state");

    nothing_private_answers("password set, signed out", Fields());

    check(post("/setup", {{"password", SECOND}}).code != 200, "setup cannot overwrite an existing password");
    check(get("/setup").code == 303, "the setup page closes once a password exists");

    r = post("/api/device/password", {{"current", PASSWORD}, {"disable", "1"}}, cookie);
    check(r.code == 400, "the password cannot be disabled");
    check(refused(get("/api/ess")), "still locked after an attempt to disable it");
    r = post("/api/device/password", {{"current", PASSWORD}, {"password", ""}}, cookie);
    check(r.code == 400, "the password cannot be changed to nothing");
    r = post("/api/device/password", {{"current", "not the password"}, {"password", SECOND}}, cookie);
    check(r.code == 403, "a change needs the current password");
    host::now_ms += 200000;

    r = post("/api/device/password", {{"current", PASSWORD}, {"password", SECOND}}, cookie);
    check(r.code == 200 && !r.cookie().empty(), "the password can be changed");
    check(refused(get("/settings", cookie)), "a change ends the old sessions");
    cookie = r.cookie();

    check(post("/login", {{"password", PASSWORD}}).code == 401, "the old password no longer works");
    host::now_ms += 200000;
    r = post("/login", {{"password", SECOND}});
    check(r.code == 200 && !r.cookie().empty(), "the new password works");

    r = post("/api/device/token", {{"current", SECOND}}, cookie);
    const std::string token = token_in(r.body);
    check(r.code == 200 && token.size() == 64, "a signed-in owner can make an API token");
    Fields bearer;
    bearer["Authorization"] = "Bearer " + token;
#ifdef BRAIN_ZERO_BLE
    check(request(HTTP_GET, "/api/device/solar", Fields(), bearer).code == 401, "solar setup requires owner session");
    check(request(HTTP_POST, "/api/device/solar", {{"slot","1"},{"action","remove"}}, bearer).code == 401,
          "a machine token cannot change solar bindings");
    check(get("/api/device/solar",cookie).code==200, "owner can view solar status");
    check(request(HTTP_POST,"/api/device/solar",{{"action","schedule"},{"enabled","1"}},bearer).code==401,
          "machine token cannot enable solar assistance");
    check(post("/api/device/solar",{{"action","schedule"},{"enabled","1"}},cookie).code==400,
          "no solar assistance without a charger");
#endif
    check(post("/api/system", {{"reboot","PRESS"}}, cookie).code == 202 && requested_restart == restart_trigger::Cause::CONSOLE,
          "signed-in restart records the web session");
    check(request(HTTP_POST, "/api/system", {{"reboot","PRESS"}}, bearer).code == 202 && requested_restart == restart_trigger::Cause::API,
          "API restart records the token transport");
    r = request(HTTP_GET, "/api/ess", Fields(), bearer);
    check(r.ran || r.code == 200, "the token reaches the control API");
    check(refused(request(HTTP_GET, "/api/device", Fields(), bearer)), "the token cannot manage the device");
    check(refused(request(HTTP_GET, "/api/firmware", Fields(), bearer)), "the token cannot manage firmware");
    check(refused(request(HTTP_POST, "/api/upload", Fields(), bearer, LOCAL, true)), "the token cannot upload settings");
    check(refused(request(HTTP_GET, "/api/ess", Fields(), bearer, "evil.example")), "the token needs a local host");

    for (int i = 0; i < 5; ++i) {
        post("/login", {{"password", "wrong password guess"}});
        host::now_ms += 1001;
    }
    check(post("/login", {{"password", SECOND}}).code == 429, "guessing is throttled");
    host::now_ms += 200000;

    r = post("/login", {{"password", SECOND}});
    cookie = r.cookie();
    host::now_ms += 12u * 60 * 60 * 1000;
    check(refused(get("/settings", cookie)), "sessions expire after 12 hours");
}

void mqtt_configured() {
    unsigned starts = host::mqtt.starts;
    mqtt_link::apply(broker("", ""));
    mqtt_settle();
    check(host::mqtt.starts == starts, "MQTT does not connect anonymously");
    mqtt_link::apply(broker("ha", ""));
    mqtt_settle();
    check(host::mqtt.starts == starts, "MQTT does not connect without a broker password");
    mqtt_link::apply(broker("", "broker secret"));
    mqtt_settle();
    check(host::mqtt.starts == starts, "MQTT does not connect without a broker user");

    const std::string cookie = post("/login", {{"password", SECOND}}).cookie();
    const unsigned saves = mqtt_saves;
    Result r = post("/api/mqtt", {{"enabled", "1"}, {"host", "broker.local"}}, cookie);
    check(!r.ran && r.code == 400 && mqtt_saves == saves, "anonymous MQTT settings are refused");

    r = post("/api/mqtt", {{"enabled", "0"}}, cookie);
    check(r.code == 200 && mqtt_saves == saves + 1, "MQTT can be saved switched off without credentials");

    r = post("/api/mqtt", {{"enabled", "1"}, {"host", "broker.example.com"}, {"user", "ha"}, {"password", "secret"}}, cookie);
    check(r.code == 400 && contains(r.body, "local network"), "a broker outside the local network is refused");
    ha::Settings away = broker("ha", "broker secret");
    snprintf(away.host, sizeof away.host, "broker.example.com");
    starts = host::mqtt.starts;
    mqtt_link::apply(away);
    mqtt_settle();
    check(host::mqtt.starts == starts, "a saved broker outside the local network is never contacted");

    starts = host::mqtt.starts;
    mqtt_link::apply(broker("ha", "broker secret"));
    mqtt_settle();
    check(host::mqtt.starts == starts + 1 && host::mqtt.running, "MQTT connects with both passwords");
    check(host::mqtt.user == "ha" && host::mqtt.password == "broker secret", "MQTT uses the broker credentials");

    const unsigned seen = battery_messages;
    mqtt_deliver("vebus_listener/external_battery", "{}");
    guarded([] { mqtt_link::loop(); });
    check(battery_messages == seen + 1, "MQTT input works once both passwords exist");
    mqtt_deliver("vebus_listener/grid_setpoint/set", "50");
    check(guarded([] { mqtt_link::loop(); }), "an MQTT setpoint is seen to reach the controller");
    mqtt_deliver("vebus_listener/grid_setpoint/set", "50", true);
    check(!guarded([] { mqtt_link::loop(); }), "a retained MQTT setpoint is not replayed");
    mqtt_deliver("vebus_listener/grid_setpoint/set", "50");
    host::now_ms += 4000;
    check(!guarded([] { mqtt_link::loop(); }), "an expired MQTT setpoint is not acted on");
}

void serial_reset() {
    const Result made = post("/login", {{"password", SECOND}});
    check(made.code == 200, "sign in before the serial reset");
    const Result minted = post("/api/device/token", {{"current", SECOND}}, made.cookie());
    const std::string token = token_in(minted.body);
    check(token.size() == 64, "a token exists before the serial reset");

    const unsigned seen = battery_messages, commands = inverter_commands;
    mqtt_deliver("vebus_listener/external_battery", "{}");  // already queued when the reset happens
    mqtt_deliver("vebus_listener/grid_setpoint/set", "50");
    check(web::reset_password(), "the physical serial reset works");
    check(!guarded([] { mqtt_link::loop(); }), "a queued MQTT setpoint is dropped without a password");
    check(battery_messages == seen && inverter_commands == commands, "queued MQTT input is dropped without a password");
    check(!host::mqtt.running, "MQTT stops when the password is cleared");
    mqtt_settle();
    check(!host::mqtt.running, "MQTT stays stopped without a password");

    Fields old;
    old["Cookie"] = made.cookie();
    old["Authorization"] = "Bearer " + token;
    nothing_private_answers("after serial reset, old credentials", old);
    check(get("/").location() == "/setup", "a serial reset returns to setup, not to an open console");

    const Result again = post("/setup", {{"password", PASSWORD}});
    check(again.code == 200, "setup works again after a reset");
    Fields stale;
    stale["Authorization"] = "Bearer " + token;
    check(refused(request(HTTP_GET, "/api/ess", Fields(), stale)), "a token from before the reset stays dead");
#ifdef BRAIN_ZERO_BLE
    // last, as it resets the password again
    mqtt_settle();
    check(host::mqtt.running, "MQTT runs again once a password is set");
    char status[1024] = "";
    mqtt_link::status_json(status, sizeof status);
    const std::string json = status, key = "\"installation_id\":\"";
    const size_t at = json.find(key) + key.size();
    const std::string topic = "brain_zero/" + json.substr(at, json.find('"', at) - at) + "/request";
    mqtt_deliver(topic.c_str(), "{}");
    mqtt_deliver(topic.c_str(), "{}");  // inside the 100 ms gap, so it has to wait
    guarded([] { mqtt_link::loop(); });
    mqtt_link::status_json(status, sizeof status);
    check(contains(status, "\"waiting\":true"), "a Home Assistant request can be waiting");
    check(web::reset_password(), "reset while a request waits");
    guarded([] { mqtt_link::loop(); });
    mqtt_link::status_json(status, sizeof status);
    check(contains(status, "\"waiting\":false"), "a waiting request does not outlive the MQTT lock");
#endif
}

// Firmware without this change could store an API token while it had no password.
void planted_token_seed() {
    uint8_t record[4 + 16 + 32 + 32] = {1};
    const std::string token(64, 'a');
    mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), reinterpret_cast<const uint8_t *>(token.c_str()), 64,
               record + 4 + 16 + 32);
    host::nvs["brain-ui/console"].assign(record, record + sizeof record);
}

void planted_token() {
    Fields h;
    h["Authorization"] = "Bearer " + std::string(64, 'a');
    nothing_private_answers("planted token", h);
    check(post("/setup", {{"password", PASSWORD}}).code == 200, "setup works over an old token-only record");
    check(refused(request(HTTP_GET, "/api/ess", Fields(), h)), "a token made before any password does not survive setup");
}

void existing_password() {
    // A device that already had a password before the update keeps it and needs no setup.
    uint8_t record[4 + 16 + 32 + 32] = {1};
    memset(record + 4, 7, 16);
    mbedtls_md_context_t md;
    mbedtls_pkcs5_pbkdf2_hmac(&md, reinterpret_cast<const uint8_t *>(PASSWORD), strlen(PASSWORD), record + 4, 16,
                              60000, 32, record + 20);
    host::nvs["brain-ui/console"].assign(record, record + sizeof record);
}

void remembered_browser() {
    const time_t start = auth_utc;
    const Fields remember{{"password", PASSWORD}, {"remember", "1"}};
    Preferences flash;
    flash.begin("brain-ui", false);
    auto reboot = [&] { host::now_ms = 1200; console_auth::begin(flash); };
    auto open = [](const std::string &cookie, const std::string &next = "/configure") {
        return request(HTTP_GET, "/login", {{"next", next}}, {{"Cookie", cookie}});
    };
    auto form = get("/login");
    check(contains(form.body, "name=\"remember\"") && !contains(form.body, "value=\"1\" checked"), "remember is opt-in");
    auto normal = post("/login", {{"password", PASSWORD}});
    check(normal.cookies.size() == 1 && normal.remembered().empty(), "normal logins only issue the session");
    auto a = post("/login", remember);
    const std::string key = a.remembered();
    check(a.code == 200 && a.cookies.size() == 2 && key.size() == 76 &&
          contains(a.cookies.front(), "Path=/login; HttpOnly; SameSite=Strict; Max-Age=2592000"), "one month scoped cookie");
    check(contains(a.headers["Set-Cookie"], "Max-Age=43200"), "short session bound unchanged");
    const auto &bytes = host::nvs["brain-ui/browsers-v1"];
    check(!bytes.empty() && std::string(bytes.begin(), bytes.end()).find(key.substr(12)) == std::string::npos,
          "no plaintext credential in flash");
    check(refused(get("/settings", key)), "long cookie alone cannot access private endpoints");
    const auto state = bytes;
    reboot();
    check(refused(get("/settings", normal.cookie())) && refused(get("/settings", a.cookie())), "RAM sessions lost");
    auth_utc = 0;
    check(open(key).code == 200 && post("/login", remember).code == 503, "no clock, no remembered login");
    check(post("/login", {{"password", PASSWORD}}).code == 200, "ordinary password login without sync");
    auth_utc = start - 1;
    check(open(key).code == 200, "clock before issue");
    auth_utc = start + 1;
    check(open(key + "0").code == 200 && open("bad_" + key).code == 200, "reject malformed cookies");
    check(request(HTTP_GET, "/login", {}, {{"Cookie", key}, {"Sec-Fetch-Site", "cross-site"}}).cookie().empty(),
          "cross-site cannot resume");
    { From away(OUTSIDE); check(open(key).cookie().empty(), "outside cannot resume"); }
    auto resumed = open("other=x; " + key + "; tail=1");
    check(resumed.location() == "/configure" && resumed.cookie() != a.cookie() && !resumed.cookie().empty() &&
          get("/settings", resumed.cookie()).code == 200, "reboot resumes a fresh short session into editor");
    check(resumed.cookies.size() == 1 && state == bytes, "no NVS churn or sliding expiry");
    check(open(key, "//other").location() == "/" && open(key, "/bad\r\nLocation: x").location() == "/",
          "no external redirect or header injection");
    check(post("/api/device/password", {{"password", SECOND}}, resumed.cookie()).code == 403,
          "remembered session still requires the password for admin changes");
    host::now_ms += 200000;
    auto b = post("/login", remember);
    check(!b.remembered().empty() && b.remembered() != key, "second browser separate");
    auto logout = post("/login/logout", {}, key + "; " + resumed.cookie());
    check(logout.code == 200 && logout.cookies.size() == 2 && contains(logout.cookies[0], "Max-Age=0") &&
          contains(logout.cookies[1], "Max-Age=0"), "sign out clears both cookies");
    check(refused(get("/settings", resumed.cookie())), "sign out invalidates sessions");
    reboot();
    check(open(key).code == 200 && open(b.remembered()).code == 303, "revocation persists, other phone unaffected");
    auth_utc = start + 30 * 86400;
    auto last = open(b.remembered());
    check(!last.cookie().empty(), "last second within original 30 days");
    ++auth_utc;
    check(open(b.remembered()).code == 200 && refused(get("/settings", last.cookie())), "absolute expiry enforced");
    host::nvs_fails = true;
    auto fail = post("/login", remember);
    check(fail.code == 503 && fail.cookies.empty(), "no cookies on failed persistence");
    host::nvs_fails = false;
    auto c = post("/login", remember);
    post("/logout", {}, c.cookie());
    reboot();
    check(open(c.remembered()).code == 200, "legacy sign out also revokes linked device");
    std::vector<Result> devices;
    for (int i = 0; i < 5; ++i) { ++auth_utc; devices.push_back(post("/login", remember)); }
    reboot();
    check(open(devices.front().remembered()).code == 200 && open(devices[1].remembered()).code == 303,
          "fifth device replaces oldest");
    const auto stale = bytes;
    check(console_auth::set_password(SECOND), "change password");
    host::nvs["brain-ui/browsers-v1"] = stale;
    reboot();
    check(open(devices.back().remembered()).code == 200, "old NVS tokens rejected after password change");
    auto d = post("/login", {{"password", SECOND}, {"remember", "1"}});
    check(!d.remembered().empty() && console_auth::reset(), "reset password");
    reboot();
    check(open(d.remembered()).location() == "/setup", "reset goes to setup");
}

const char SETUP_SSID[] = "bz-setup-0001";

void program_unit() {  // what provision_unit.py writes at 0x671000
    uint8_t b[122] = {'B', 'Z', 'S', '1'};
    strcpy(reinterpret_cast<char *>(b + 4), SETUP_SSID);
    strcpy(reinterpret_cast<char *>(b + 37), "abcdefghjkmnpqrstuvwxyz2");
    strcpy(reinterpret_cast<char *>(b + 102), "BZC-TEST-0001");
    uint32_t sum = 2166136261u;
    for (size_t i = 0; i < 118; ++i) sum = (sum ^ b[i]) * 16777619u;
    memcpy(b + 118, &sum, 4);
    std::copy(b, b + sizeof b, host::spiffs.begin() + 4096);
}

void run_loop(unsigned steps) {
    while (steps--) {
        host::now_ms += 1000;
        guarded([] { web::loop(); });
    }
}

void test_discovery() {
    const char *unit = "brain-zero-000001"; // station MAC supplied by HostWiFi
    host::fail_discovery_once = true;
    run_loop(12);
    check(host::discovery_target == unit && host::mdns_hosts[unit] == host::sta_ip,
          "DNS-SD retries and advertises the hardware-specific target");
    host::sta_ip = uint32_t(IPAddress(192, 168, 4, 88));
    run_loop(8);
    check(host::discovery_target == unit && host::mdns_hosts[unit] == host::sta_ip,
          "a new DHCP address restores the service on the same target");
}

void product(const std::string &mode) {
    device_settings::Network setup;
    check(factory_data::setup_network(setup) && !strcmp(setup.ssid, SETUP_SSID), "the programmed setup network is read");
    if (mode == "product-configured") {
        check(host::joined == "testnet", "with a password the unit joins the owner's network");
        check(web::reset_password(), "service reset works");
        run_loop(40);
        check(host::ap_active, "without a password it opens its protected setup AP");
        return;
    }
    check(host::ap_active && host::joins == 0, "AUM-5-2: without a password it opens setup AP and joins no network");
    host::local_ip = uint32_t(IPAddress(192,168,4,1));
    if (mode != "product-new") return;

    check(get("/mcp").code == 404, "GEC-3: the product build has no MCP service");
    check(contains(get("/setup").body, "not encrypted"), "SCM-1: setup says that the link is not encrypted");
    Result r = post("/setup", {{"password", PASSWORD}});
    const std::string cookie = r.cookie();
    check(r.code == 200, "setup on the setup network works");
    check(contains(get("/login").body, "not encrypted"), "SCM-1: sign-in says that the link is not encrypted");

    r = get("/api/device/log", cookie);
    check(r.code == 200 && contains(r.body, "password set") && contains(r.body, "uptime"), "LGM-1, LGM-4: setup is logged with time");
    check(refused(get("/api/device/log")), "the log needs a sign-in");
    post("/login", {{"password", "wrong password guess"}});
    check(contains(get("/api/device/log", cookie).body, "sign-in failed"), "LGM-1: a refused sign-in is logged");
    host::now_ms += 200000;
    post("/login", {{"password", PASSWORD}});
    check(contains(get("/api/device/log", cookie).body, "signed in"), "LGM-1: a sign-in is logged");
    post("/api/ess", {{"enabled", "0"}}, cookie);
    guarded([] { web::loop(); });
    check(contains(get("/api/device/log", cookie).body, "settings change"), "LGM-1: a settings change is logged");
    host::nvs_fails = false;
    check(host::nvs.count("seclog/events") == 1, "LGM-2: the log is in flash");

    for (unsigned i = 0; i < 500; ++i) security_log::add(security_log::Event::SIGN_IN_FAILED);
    std::string log = get("/api/device/log", cookie).body;
    check(contains(log, "password set") && contains(log, "(500 times)"), "guessing cannot push the history out");
    for (unsigned i = 0; i < 120; ++i)
        security_log::add(i % 2 ? security_log::Event::SIGNED_IN : security_log::Event::SIGNED_OUT);
    security_log::add(security_log::Event::TOKEN_CREATED);
    log = get("/api/device/log", cookie).body;
    check(std::count(log.begin(), log.end(), '#') == 48, "LGM-3: 48 events are kept");
    check(log.find("API token created") < log.find("signed in"), "LGM-3: the latest event is kept");

    check(post("/api/device/erase", {{"current", PASSWORD}}, cookie).code == 400, "DLM-1: no erase by accident");
    check(post("/api/device/erase", {{"current", "not the password"}, {"confirm", "ERASE"}}, cookie).code == 403,
          "DLM-1: erase needs the password");
    host::now_ms += 200000;
    check(refused(post("/api/device/erase", {{"current", PASSWORD}, {"confirm", "ERASE"}})), "DLM-1: erase needs a session");
    restart_busy = true;
    check(post("/api/device/erase", {{"current", PASSWORD}, {"confirm", "ERASE"}}, cookie).code == 409,
          "DLM-1: no erase during inverter operations");
    factory_data::resume_erase();
    check(!host::nvs.empty(), "a refused erase deletes nothing");
    restart_busy = false;
    const auto restarts_before_erase = restarts;
    r = post("/api/device/erase", {{"current", PASSWORD}, {"confirm", "ERASE"}}, cookie);
    check(r.code == 200 && restarts == restarts_before_erase + 1 && requested_restart == restart_trigger::Cause::FACTORY_ERASE,
          "DLM-1: the owner can erase and the restart is attributed to factory erase");

    std::fill(host::coredump.begin(), host::coredump.begin() + 64, 'S');
    host::dump_erase_fails = true;  // power lost half-way
    factory_data::resume_erase();
    host::nvs["late/leftover"].assign(8, 1);
    host::dump_erase_fails = false;  // the next start
    factory_data::resume_erase();
    check(host::nvs.empty(), "DLM-1: an interrupted erase completes, all of NVS is gone");
    check(std::count(host::coredump.begin(), host::coredump.end(), 0xff) == long(host::coredump.size()),
          "DLM-1: the core dump is gone");
    check(factory_data::setup_network(setup) && !strcmp(setup.ssid, SETUP_SSID), "the setup network survives an erase");
    host::nvs["ess/settings"].assign(8, 1);
    factory_data::resume_erase();
    check(!host::nvs.empty(), "a finished erase does not repeat");

    host::spiffs[4096 + 40] ^= 1;
    check(!factory_data::setup_network(setup), "a damaged factory record is not used");
}

void qr_setup() {
    host::sta_ip = uint32_t(IPAddress(192,168,68,20));
    check(host::ap_active && !host::joins, "factory setup creates AP without joining stale station credentials");
    host::local_ip = uint32_t(WiFi.softAPIP());
    check(contains(get("/api/onboarding").body, SETUP_SSID), "QR identity names this factory label");
    host::local_ip = uint32_t(WiFi.localIP());
    check(get("/api/onboarding").code == 404, "public setup identity is AP-interface only");
    check(post("/setup", {{"password", PASSWORD}}).code == 403, "unclaimed device cannot be claimed through STA");
    host::local_ip = uint32_t(WiFi.softAPIP());
    Result r = post("/setup", {{"password", PASSWORD}});const std::string cookie = r.cookie();
    check(r.code == 200 && !cookie.empty(), "owner claims setup over protected AP");
    check(get("/api/device/wifi/scan").code == 401, "network scan requires owner sign-in");
    check(get("/api/device/wifi/scan", cookie).code == 200, "owner can request asynchronous network scan");
    host::wifi_up = false;
    check(post("/api/device/wifi", {{"ssid","testnet"},{"password","wrong-password"}},cookie).code == 200, "bad-key trial accepted");
    run_loop(95);
    check(host::ap_active && !host::nvs.count("brain-ui/wifi"), "failed trial retains AP and stores no new network");
    check(contains(get("/api/device",cookie).body,"Previous Wi-Fi network restored."), "failed trial exposes recoverable status");
    host::wifi_up = true;
    check(post("/api/device/wifi", {{"ssid","testnet"},{"password","correct-password"}},cookie).code == 200, "second trial works without reset");
    run_loop(1);
    check(post("/api/device/wifi/keep",{},cookie).code == 409, "AP client cannot falsely confirm home reachability");
    check(!host::nvs.count("brain-ui/wifi"), "unconfirmed network stays out of NVS");
    host::local_ip = uint32_t(WiFi.localIP());
    check(post("/api/device/wifi/keep",{},cookie).code == 409, "AP peer cannot confirm merely by addressing the station IP");
    host::remote_ip = uint32_t(IPAddress(192,168,68,50));
    check(post("/api/device/wifi/keep",{},cookie).code == 200, "home-interface confirmation saves network");
    check(host::nvs.count("brain-ui/wifi"), "confirmed network persists");
    run_loop(2);
    check(!host::ap_active && host::mode == WIFI_MODE_STA, "setup AP closes only after successful home confirmation");
    check(get("/api/onboarding").code == 404, "setup identity closes with AP");
    check(post("/api/device/wifi/forget", {{"confirm","FORGET"}}).code == 401, "forget requires owner session");
    check(post("/api/device/wifi/forget", {}, cookie).code == 400 && host::nvs.count("brain-ui/wifi"), "unconfirmed forget preserves credentials");
    restart_busy = true;
    check(post("/api/device/wifi/forget", {{"confirm","FORGET"}}, cookie).code == 409 && host::nvs.count("brain-ui/wifi"), "busy restart preserves network");
    restart_busy = false;
    host::nvs_fails = true;
    check(post("/api/device/wifi/forget", {{"confirm","FORGET"}}, cookie).code == 500 &&
          requested_restart == restart_trigger::Cause::NONE && host::nvs.count("brain-ui/wifi"),
          "storage failure cancels the reserved Wi-Fi forget restart");
    host::nvs_fails = false;
    const auto previous_restarts = restarts;
    check(post("/api/device/wifi/forget", {{"confirm","FORGET"}}, cookie).code == 200 && restarts == previous_restarts + 1, "forget queues the controller restart");
    check(requested_restart == restart_trigger::Cause::FORGET_WIFI, "Wi-Fi forget records its restart trigger");
    check(!host::nvs.count("brain-ui/wifi"), "forget removes saved Wi-Fi before acknowledging");
    check(web::password_set(), "forget retains the owner password");
}

#ifdef BRAIN_ZERO_INSTALLER
void commissioned_invitation(bool labelled) {
    const char *invite = "/api/device/installer/invite";
    auto signed_in = post("/login", {{"password", PASSWORD}}).cookie();
    check(!signed_in.empty(), "legacy owner can sign in");
    const char *nearby="/api/device/installer/nearby";
    const char *decision=labelled?"approve":"decline";
    check(refused(get(nearby)), "only the owner can see the comparison");
    check(refused(post(nearby,{{"id","abcdef12"},{"decision",decision}})), "only the owner can decide");
    check(contains(get(nearby,signed_in).body,"true"), "owner sees the pending request");
    check(post(nearby,{{"id","expired"},{"decision",decision}},signed_in).code==409, "stale decision refused");
    check(post(nearby,{{"id","abcdef12"},{"decision",decision}},signed_in).code==200, "current decision accepted");
    check(post(nearby,{{"id","abcdef12"},{"decision",decision}},signed_in).code==409, "decision consumed once");
    check(refused(post(invite)), "the invitation needs an owner session");
    installer_ble::available = false;
    check(post(invite, {}, signed_in).code == 409 && !host::nvs.count("brain-ui/installer-ap"),
          "an occupied controller keeps its current radio settings");
    installer_ble::available = true;
    const auto first = post(invite, {}, signed_in);
    const char *ssid = labelled ? SETUP_SSID : "bz-000000000001";
    check(first.code == 200 && contains(first.body, ssid) && first.headers.at("Cache-Control") == "no-store",
          "the owner receives the setup network on the station interface");
    check(host::nvs.count("brain-ui/installer-ap") == (labelled ? 0u : 1u),
          "only a legacy controller needs a generated key");
    run_loop(2);
    check(host::ap_active && host::joined == "testnet", "setup AP and the saved station are active");
    host::local_ip = uint32_t(WiFi.softAPIP());
    check(post(invite, {}, signed_in).code == 409, "the setup AP cannot issue another invitation");
    host::local_ip = host::sta_ip;
    run_loop(182);
    check(!host::ap_active && host::joined == "testnet" && installer_ble::closed == 1,
          "expiration closes the claim and restores the normal Dashboard");
    check(post(invite, {}, signed_in).body == first.body, "the next owner invitation reuses the correct key");
}
#endif
}  // namespace

int main(int argc, char **argv) {
    const std::string mode = argc > 1 ? argv[1] : "lifecycle";
    const bool qr = mode == "qr-setup" || mode.compare(0,9,"ap-fault:") == 0;
    if (mode != "no-wifi" && mode != "product-new" && !qr) store_wifi();
    if (mode.compare(0, 7, "product") == 0 || qr) program_unit();
    if (mode == "product-configured") existing_password();
    if (mode == "planted-token") planted_token_seed();
    if (mode == "existing-password" || mode == "remember") existing_password();
    host::radio_fails = mode == "radio-fails";
    if (mode.compare(0, 6, "fault:") == 0) host::radio_fault = mode.substr(6);
    if (mode.compare(0,9,"ap-fault:") == 0) host::radio_fault = mode.substr(9);
#ifdef BRAIN_ZERO_INSTALLER
    if (mode.rfind("invite-",0) == 0) {
        if (mode == "invite-labelled") program_unit();
        existing_password();
        host::local_ip = host::sta_ip = uint32_t(IPAddress(192,168,10,20));
        host::remote_ip = uint32_t(IPAddress(192,168,10,21));
        web::begin();
        commissioned_invitation(mode == "invite-labelled");
        printf("%s: %u checks, %u failed\n", mode.c_str(), checks, failures);
        return failures ? 1 : 0;
    }
#endif
    web::begin();
    mqtt_link::begin(ha::Settings());

    if (mode == "remember") { remembered_browser();
    } else if (mode == "discovery") { test_discovery();
    } else if (mode == "qr-setup") { qr_setup();
    } else if (mode.compare(0,9,"ap-fault:") == 0) {
        check(!host::radio_started && !host::ap_active, "AP does not start when key, width or initial country limits fail");
    } else if (mode == "lifecycle") {
        factory_state();
        mqtt_before_setup();
        configured(setup());
        mqtt_configured();
        serial_reset();
    } else if (mode == "planted-token") {
        planted_token();
    } else if (mode == "existing-password") {
        check(get("/").location() == "/login", "an upgraded device with a password goes to /login, not setup");
        const Result r = post("/login", {{"password", PASSWORD}});
        check(r.code == 200 && !r.cookie().empty(), "a password set by older firmware still works");
        mqtt_link::apply(broker("ha", "broker secret"));
        mqtt_settle();
        check(host::mqtt.running, "MQTT carries on across the update when a password was already set");
    } else if (mode == "radio-fails") {
        check(!host::joins, "no joining when the radio limits cannot be applied");
    } else if (mode.compare(0, 6, "fault:") == 0) {
        check(!host::joins && !host::radio_started, "the radio stays off when a limit does not hold");
        WiFi.begin("testnet", "");
        check(!host::joins && !host::radio_started, "the library's own reconnect cannot start it either");
    } else if (mode == "radio-restart") {
        WiFi.mode(WIFI_OFF);
        check(host::width == WIFI_BW_HT40 && host::tx_qdbm == 80, "switching off forgets the limits, as on the chip");
        host::width_at_start = 0;
        WiFi.begin("testnet", "");  // Arduino's disconnect handler, without start_station
        check(host::joins == 2 && host::width_at_start == WIFI_BW_HT20 && host::joined_width == WIFI_BW_HT20,
              "a restart by the library is at 20 MHz");
        check(host::joined_qdbm == 60 && host::country == "DE", "a restart by the library keeps power and channels");
        check(!host::width_changed_live, "the width is never changed on a running radio");
        WiFi.mode(WIFI_OFF);
        check(!WiFi.mode(WIFI_MODE_AP) && !host::radio_started, "an access point cannot start");
        check(!WiFi.mode(WIFI_MODE_APSTA) && !host::radio_started, "station plus access point cannot start");
    } else if (mode.compare(0, 7, "product") == 0) {
        product(mode);
    } else if (mode == "no-wifi") {
        // web::begin returns early without Wi-Fi settings; the MQTT lock must not depend on the routes.
        mqtt_before_setup();
    } else {
        return 2;
    }
    printf("%s: %u checks, %u failed\n", mode.c_str(), checks, failures);
    return failures ? 1 : 0;
}
