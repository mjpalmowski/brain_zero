// WiFi.mode(WIFI_OFF) deinitialises the driver, which then starts again at 40 MHz and full power, and the
// Wi-Fi library can restart it from its own reconnect handler. So the limits belong to esp_wifi_start, not
// to start_station: platformio.ini links every caller to the function below (-Wl,--wrap=esp_wifi_start),
// and holds() refers to the wrapped name, so that the link fails without that flag.
#include "radio_guard.h"

#include <Arduino.h>
#include <esp_err.h>
#include <esp_wifi.h>

#include "radio_limits.h"

extern "C" esp_err_t __real_esp_wifi_start();

namespace {
int8_t power_limit() {
#ifdef WIFI_TX_POWER_QDBM
    return radio_limits::tx_power(WIFI_TX_POWER_QDBM);
#else
    return radio_limits::tx_power(radio_limits::MAX_TX_QDBM);
#endif
}
}  // namespace

namespace radio_guard {
bool holds() {
    wifi_mode_t mode = WIFI_MODE_NULL;
    wifi_bandwidth_t width = WIFI_BW_HT40;
    int8_t power = 127;
    esp_err_t (*volatile linked)() = __real_esp_wifi_start;  // unresolved without --wrap. Keep it.
    return linked && esp_wifi_get_mode(&mode) == ESP_OK && mode == WIFI_MODE_STA &&
           esp_wifi_get_bandwidth(WIFI_IF_STA, &width) == ESP_OK && width == WIFI_BW_HT20 &&
           esp_wifi_get_max_tx_power(&power) == ESP_OK && power <= power_limit();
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
    if (result == ESP_OK && mode != WIFI_MODE_STA) result = ESP_FAIL;  // no access point in this product
    // The width before the start, so that 40 MHz is never offered. Only if it differs, because changing it
    // makes the driver cycle the interface.
    wifi_bandwidth_t width = WIFI_BW_HT40;
    if (result == ESP_OK) result = esp_wifi_get_bandwidth(WIFI_IF_STA, &width);
    if (result == ESP_OK && width != WIFI_BW_HT20) result = esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
    bool started = false;
    if (result == ESP_OK) {
        result = __real_esp_wifi_start();
        started = result == ESP_OK;
    }
    // The country before the power: setting it can change the power. Both need a started radio.
    if (result == ESP_OK) result = esp_wifi_set_country_code(radio_limits::COUNTRY, false);
    if (result == ESP_OK) result = esp_wifi_set_max_tx_power(power_limit());
    if (result == ESP_OK && !radio_guard::holds()) result = ESP_FAIL;
    if (result != ESP_OK) {
        if (started) esp_wifi_stop();
        Serial0.printf("# wifi: radio limits not applied (%s), radio stays off\n", esp_err_to_name(result));
    }
    return result;
}
