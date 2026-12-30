#include "console_auth.h"

#include <Preferences.h>
#include <esp_system.h>
#include <time.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#if CONFIG_IDF_TARGET_ESP32S3
#include "console_password_s3.h"
#endif

namespace console_auth {
namespace {
constexpr char KEY[] = "console";
constexpr char COOKIE[] = "bz_session=";
constexpr char DEVICE_COOKIE[] = "bz_remember=";
constexpr char DEVICES_KEY[] = "browsers-v1";
constexpr uint32_t REMEMBER_S = 30u * 24 * 60 * 60;
constexpr uint32_t CLOCK_SET = 1767225600; // 2026-01-01, as in main.cpp
constexpr uint32_t SESSION_MS = 12u * 60 * 60 * 1000;
constexpr uint32_t PASSWORD_ROUNDS = 60000;
struct Record {
    uint32_t version = 1;
    uint8_t salt[16] = {}, password[32] = {}, api_token[32] = {};
};
struct Session {
    char token[65] = {};
    uint32_t started = 0;
    int device = -1;
};
// Keep the existing password/API record compatible with OTA rollback. Its random
// salt also invalidates this separate record on a password change in older firmware.
struct Browser {
    uint32_t issued = 0;
    uint8_t digest[32] = {};
};
struct Browsers {
    uint8_t salt[16] = {};
    Browser entries[4];
};
Browsers browsers;
Preferences *prefs = nullptr;
Record record;
Session sessions[4];
uint32_t last_failure = 0;
unsigned failures = 0;

bool any(const uint8_t *value, size_t len) {
    uint8_t out = 0;
    for (size_t i = 0; i < len; ++i) out |= value[i];
    return out != 0;
}
bool equal(const void *a, const void *b, size_t len) {
    const auto *left = static_cast<const uint8_t *>(a), *right = static_cast<const uint8_t *>(b);
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < len; ++i) diff |= left[i] ^ right[i];
    return diff == 0;
}
bool save(const Record &next) {
    if (!prefs || prefs->putBytes(KEY, &next, sizeof next) != sizeof next) return false;
    record = next;
    return true;
}
void clear_sessions() {
    for (auto &s : sessions) s = Session{};
}
bool password_hash(const String &password, const uint8_t (&salt)[16], uint8_t (&hash)[32], bool verifying = false) {
    if (password.length() < 12 || password.length() > 64 || strlen(password.c_str()) != password.length()) return false;
#if CONFIG_IDF_TARGET_ESP32S3
    if (verifying && console_password_s3::available() &&
        console_password_s3::derive(reinterpret_cast<const uint8_t *>(password.c_str()), password.length(),
                                    salt, PASSWORD_ROUNDS, hash)) return true;
#endif
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    const auto *sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    const int ok = mbedtls_md_setup(&ctx, sha, 1) == 0 &&
        mbedtls_pkcs5_pbkdf2_hmac(&ctx, reinterpret_cast<const uint8_t *>(password.c_str()),
            password.length(), salt, sizeof salt, PASSWORD_ROUNDS, sizeof hash, hash) == 0;
    mbedtls_md_free(&ctx);
    return ok;
}
void random_token(char (&out)[65]) {
    uint8_t bytes[32];
    esp_fill_random(bytes, sizeof bytes);
    for (size_t i = 0; i < sizeof bytes; ++i) snprintf(out + i * 2, 3, "%02x", unsigned(bytes[i]));
}
bool active(const Browser &device, time_t utc) {
    return device.issued >= CLOCK_SET && utc >= device.issued && utc - device.issued < REMEMBER_S;
}
bool valid(const Session &s, uint32_t now) {
    return s.token[0] && now - s.started < SESSION_MS &&
        (s.device < 0 || active(browsers.entries[s.device], time(nullptr)));
}
const char *cookie_value(const String &cookie, const char *name) {
    const size_t n = strlen(name);
    const char *p = cookie.c_str();
    while (*p) {
        while (*p == ' ' || *p == ';') ++p;
        const char *end = strchr(p, ';');
        if (!end) end = p + strlen(p);
        if (size_t(end - p) == n + 64 && !strncmp(p, name, n)) return p + n;
        p = end;
    }
    return nullptr;
}
Session *find(const String &cookie, uint32_t now) {
    const char *token = cookie_value(cookie, COOKIE);
    if (token) for (auto &s : sessions)
        if (valid(s, now) && equal(s.token, token, 64)) return &s;
    return nullptr;
}
bool digest(const char *token, uint8_t (&out)[32]) {
    return mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                      reinterpret_cast<const uint8_t *>(token), 64, out) == 0;
}
int device_index(const String &cookie) {
    const char *token = cookie_value(cookie, DEVICE_COOKIE);
    uint8_t hash[32];
    if (!token || !digest(token, hash)) return -1;
    for (int i = 0; i < int(sizeof browsers.entries / sizeof(Browser)); ++i) {
        const auto &b = browsers.entries[i];
        if (b.issued && equal(b.digest, hash, sizeof hash)) return i;
    }
    return -1;
}
bool replace_device(int index, const Browser &entry) {
    Browsers next = browsers;
    memcpy(next.salt, record.salt, sizeof next.salt);
    next.entries[index] = entry;
    if (!prefs || prefs->putBytes(DEVICES_KEY, &next, sizeof next) != sizeof next) return false;
    for (auto &s : sessions) if (s.device == index) s = Session{};
    browsers = next;
    return true;
}
void forget_all() {
    browsers = Browsers{};
    // Even if removal fails, the new password salt makes the old list unusable.
    if (prefs && prefs->isKey(DEVICES_KEY)) prefs->remove(DEVICES_KEY);
    clear_sessions();
}
}

void begin(Preferences &store) {
    prefs = &store;
    clear_sessions();
    record = Record{};
    browsers = Browsers{};
    Record loaded;
    if (store.getBytesLength(KEY) == sizeof loaded && store.getBytes(KEY, &loaded, sizeof loaded) == sizeof loaded &&
        loaded.version == record.version) record = loaded;
    Browsers saved;
    if (enabled() && store.getBytesLength(DEVICES_KEY) == sizeof saved &&
        store.getBytes(DEVICES_KEY, &saved, sizeof saved) == sizeof saved &&
        equal(saved.salt, record.salt, sizeof saved.salt)) browsers = saved;
}
bool enabled() { return any(record.password, sizeof record.password); }
bool has_token() { return any(record.api_token, sizeof record.api_token); }
bool throttled(uint32_t now) {
    return failures && now - last_failure < (failures >= 5 ? 30000u : 1000u);
}
bool check_password(const String &password, uint32_t now) {
    if (!enabled() || throttled(now)) return false;
    uint8_t hash[32];
    const bool matches = password_hash(password, record.salt, hash, true) && equal(hash, record.password, sizeof hash);
    for (size_t i = 0; i < sizeof hash; ++i) static_cast<volatile uint8_t *>(hash)[i] = 0;
    if (matches) {
        failures = 0;
        return true;
    }
    if (now - last_failure >= 120000) failures = 0;
    last_failure = now;
    if (failures < 5) ++failures;
    return false;
}
bool set_password(const String &password) {
    // A token stored while there was no password (older firmware allowed that) must not survive setup.
    Record next = enabled() ? record : Record{};
    esp_fill_random(next.salt, sizeof next.salt);
    if (!password_hash(password, next.salt, next.password) || !save(next)) return false;
    forget_all();
    failures = 0;
    return true;
}
bool reset() {
    if (!save(Record{})) return false;
    forget_all();
    failures = 0;
    return true;
}
bool rotate_token(char (&token)[65]) {
    if (!enabled()) return false;
    Record next = record;
    random_token(token);
    return mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
        reinterpret_cast<const uint8_t *>(token), 64, next.api_token) == 0 && save(next);
}
Access access(const String &cookie, const String &authorization, uint32_t now) {
    if (!enabled()) return Access::NONE;
    if (find(cookie, now)) return Access::SESSION;
    if (has_token() && authorization.startsWith("Bearer ") && authorization.length() == 71) {
        uint8_t hash[32];
        if (mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
            reinterpret_cast<const uint8_t *>(authorization.c_str() + 7), 64, hash) == 0 &&
            equal(hash, record.api_token, sizeof hash)) return Access::API;
    }
    return Access::NONE;
}
static String new_session(uint32_t now, int device) {
    auto *slot = &sessions[0];
    for (auto &s : sessions) {
        if (!valid(s, now)) { slot = &s; break; }
        if (now - s.started > now - slot->started) slot = &s;
    }
    random_token(slot->token);
    slot->started = now;
    slot->device = device;
    return String(COOKIE) + slot->token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=43200";
}
String sign_in(uint32_t now) { return new_session(now, -1); }

bool browser_login(const String &cookie, uint32_t now, bool remember, String &session, String &device) {
    if (!enabled()) return false;
    if (!remember) {
        if (!sign_out(cookie, now)) return false;
        session = sign_in(now);
        if (cookie_value(cookie, DEVICE_COOKIE)) device = FORGET;
        return true;
    }
    const time_t utc = time(nullptr);
    if (utc < CLOCK_SET || uint64_t(utc) > UINT32_MAX) return false;
    int index = device_index(cookie);
    if (index < 0) {
        index = 0;
        for (int i = 0; i < int(sizeof browsers.entries / sizeof(Browser)); ++i) {
            if (!active(browsers.entries[i], utc)) { index = i; break; }
            if (browsers.entries[i].issued < browsers.entries[index].issued) index = i;
        }
    }
    char token[65];
    random_token(token);
    Browser entry;
    entry.issued = uint32_t(utc);
    if (!digest(token, entry.digest) || !replace_device(index, entry)) return false;
    if (auto *s = find(cookie, now)) *s = Session{};
    device = String(DEVICE_COOKIE) + token + "; Path=/login; HttpOnly; SameSite=Strict; Max-Age=" + String(REMEMBER_S);
    session = new_session(now, index);
    return true;
}

String resume(const String &cookie, uint32_t now) {
    const int index = device_index(cookie);
    if (!enabled() || index < 0 || !active(browsers.entries[index], time(nullptr))) return String();
    return new_session(now, index);
}

bool sign_out(const String &cookie, uint32_t now) {
    auto *s = find(cookie, now);
    const int index = device_index(cookie);
    const int linked = s ? s->device : -1;
    if (s) *s = Session{};
    if (linked >= 0 && linked != index && !replace_device(linked, Browser{})) return false;
    return index < 0 || replace_device(index, Browser{});
}
}
