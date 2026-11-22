// ESP32-S3-WROOM-1 EU type examination (Eurofins, notified body 0980, 26 Jan 2022, project
// 1732-01-2022-117324): Wi-Fi 2412-2472 MHz, 19.9 dBm EIRP rated, PCB antenna 3.26 dBi.
// It does not state 40 MHz operation, so the product is 20 MHz only. radio_guard.cpp applies all of this.
#pragma once

#include <stdint.h>

namespace radio_limits {
constexpr char COUNTRY[] = "DE";  // EU rules, channels 1-13, whatever country an access point advertises
constexpr int CERTIFIED_EIRP_CENTI_DBM = 1990, ANTENNA_CENTI_DBI = 326;
constexpr int MAX_TX_QDBM = 60;   // 15.00 dBm, the SDK step that leaves room for tolerance
static_assert(MAX_TX_QDBM * 25 + ANTENNA_CENTI_DBI <= CERTIFIED_EIRP_CENTI_DBM - 100,
              "transmit power must stay at least 1 dB inside the module's certificate");
// A build may ask for less, never for more.
constexpr int8_t tx_power(int requested) {
    return int8_t(requested >= 8 && requested < MAX_TX_QDBM ? requested : MAX_TX_QDBM);
}
}  // namespace radio_limits
