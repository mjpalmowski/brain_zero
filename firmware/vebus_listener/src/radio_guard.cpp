// WiFi.mode(WIFI_OFF) deinitialises the driver, which then starts again at 40 MHz and full power, and the
// Wi-Fi library can restart it from its own reconnect handler. So the limits belong to esp_wifi_start, not
// to start_station: platformio.ini links every caller to the function below (-Wl,--wrap=esp_wifi_start),
// and holds() refers to the wrapped name, so that the link fails without that flag.
#include "radio_guard.h"

#include <Arduino.h>
#include <esp_err.h>
#include <esp_wifi.h>
#include <string.h>

#include "radio_limits.h"

extern "C" esp_err_t __real_esp_wifi_start();

namespace {
char setup_ssid[33] = {}, setup_password[65] = {};
bool ap_mode(wifi_mode_t mode) { return mode == WIFI_MODE_APSTA; }
bool ap_config_ok() {
    wifi_config_t config = {};
    return setup_ssid[0] && esp_wifi_get_config(WIFI_IF_AP, &config) == ESP_OK &&
        config.ap.authmode == WIFI_AUTH_WPA2_PSK && config.ap.pairwise_cipher == WIFI_CIPHER_TYPE_CCMP &&
        (config.ap.ssid_len == 0 || config.ap.ssid_len == strlen(setup_ssid)) && !memcmp(config.ap.ssid, setup_ssid, strlen(setup_ssid)) &&
        !memcmp(config.ap.password, setup_password, strlen(setup_password) + 1);
}
bool width_ok(wifi_interface_t iface) {
    wifi_bandwidth_t width = WIFI_BW_HT40;
    return esp_wifi_get_bandwidth(iface, &width) == ESP_OK && width == WIFI_BW_HT20;
}
esp_err_t limit_width(wifi_interface_t iface) {
    wifi_bandwidth_t width = WIFI_BW_HT40;
    esp_err_t result = esp_wifi_get_bandwidth(iface, &width);
    return result == ESP_OK && width != WIFI_BW_HT20 ? esp_wifi_set_bandwidth(iface, WIFI_BW_HT20) : result;
}
int8_t power_limit() {
#ifdef WIFI_TX_POWER_QDBM
    return radio_limits::tx_power(WIFI_TX_POWER_QDBM);
#else
    return radio_limits::tx_power(radio_limits::MAX_TX_QDBM);
#endif
}
}  // namespace

namespace radio_guard {
bool setup_network(const char *ssid, const char *password) {
    const size_t n = strlen(ssid), p = strlen(password);
    if (!n || n > 32 || p < 12 || p > 63) return false;
    memcpy(setup_ssid, ssid, n + 1); memcpy(setup_password, password, p + 1);
    return true;
}
bool holds() {
    wifi_mode_t mode = WIFI_MODE_NULL;
    int8_t power = 127;
    esp_err_t (*volatile linked)() = __real_esp_wifi_start;  // unresolved without --wrap. Keep it.
    if (!linked || esp_wifi_get_mode(&mode) != ESP_OK ||
        (mode != WIFI_MODE_STA && !ap_mode(mode)) ||
        esp_wifi_get_max_tx_power(&power) != ESP_OK || power > power_limit()) return false;
    if (mode != WIFI_MODE_AP && !width_ok(WIFI_IF_STA)) return false;
    if (ap_mode(mode)) {
        if (!width_ok(WIFI_IF_AP) || !ap_config_ok()) return false;
    }
    return true;
}

unsigned link_mhz() {
    wifi_ap_record_t ap = {};
    wifi_phy_mode_t phy = WIFI_PHY_MODE_HT40;
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK || esp_wifi_sta_get_negotiated_phymode(&phy) != ESP_OK) return 0;
    return phy == WIFI_PHY_MODE_HT40 ? 40 : 20;
}
}  // namespace radio_guard

extern "C" esp_err_t __wrap_esp_wifi_start() {
    wifi_mode_t mode = WIFI_MODE_NULL;
    esp_err_t result = esp_wifi_get_mode(&mode);
    if (result == ESP_OK && mode != WIFI_MODE_STA && !ap_mode(mode)) result = ESP_FAIL;
    // The width before the start, so that 40 MHz is never offered. Only if it differs, because changing it
    // makes the driver cycle the interface.
    if (result == ESP_OK && mode != WIFI_MODE_AP) result = limit_width(WIFI_IF_STA);
    if (result == ESP_OK && ap_mode(mode)) {
        if (!setup_ssid[0]) result = ESP_FAIL;
        if (result == ESP_OK) result = limit_width(WIFI_IF_AP);
        wifi_config_t config = {};
        memcpy(config.ap.ssid, setup_ssid, sizeof config.ap.ssid);
        memcpy(config.ap.password, setup_password, sizeof config.ap.password);
        config.ap.ssid_len = strlen(setup_ssid);
        config.ap.authmode = WIFI_AUTH_WPA2_PSK;
        config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
        config.ap.channel = 1; config.ap.max_connection = 3; config.ap.beacon_interval = 100;
        // Install the unique key BEFORE the radio starts: never broadcast an open default AP.
        if (result == ESP_OK) result = esp_wifi_set_config(WIFI_IF_AP, &config);
        // A factory setup must not autojoin stale SDK station credentials before an owner claims it.
        wifi_config_t station = {};
        if (result == ESP_OK && mode == WIFI_MODE_APSTA) result = esp_wifi_set_config(WIFI_IF_STA, &station);
        if (result == ESP_OK && (!ap_config_ok() || !width_ok(WIFI_IF_AP) || !width_ok(WIFI_IF_STA))) result = ESP_FAIL;
        // Start quietly as a station with empty credentials. The power-setting API is valid only
        // after start; country.max_tx_power is READ ONLY. Enable AP only after the real cap is set.
        if (result == ESP_OK) result = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    bool started = false;
    if (result == ESP_OK) {
        result = __real_esp_wifi_start();
        started = result == ESP_OK;
    }
    // The country before the power: setting it can change the power. Both need a started radio.
    if (result == ESP_OK) result = esp_wifi_set_country_code(radio_limits::COUNTRY, false);
    if (result == ESP_OK) result = esp_wifi_set_max_tx_power(power_limit());
    if (result == ESP_OK && !radio_guard::holds()) result = ESP_FAIL;
    if (result == ESP_OK && ap_mode(mode)) {
        wifi_country_t actual = {};
        if (esp_wifi_get_country(&actual) != ESP_OK || memcmp(actual.cc, "DE", 2) || actual.schan != 1 ||
            actual.nchan != 13 || actual.policy != WIFI_COUNTRY_POLICY_MANUAL) result = ESP_FAIL;
        if (result == ESP_OK) result = esp_wifi_set_mode(mode); // AP beacons start with the cap already active
        if (result == ESP_OK && !radio_guard::holds()) result = ESP_FAIL;
    }
    if (result != ESP_OK) {
        if (started) esp_wifi_stop();
        Serial0.printf("# wifi: radio limits not applied (%s), radio stays off\n", esp_err_to_name(result));
    }
    return result;
}
