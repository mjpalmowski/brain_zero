#pragma once
#include <stdint.h>

namespace restart_trigger {
// These values and the record layout are shared by both OTA slots.
enum class Cause : uint8_t {
    NONE = 0, CONSOLE = 1, API = 2, MQTT = 3, FORGET_WIFI = 4, FACTORY_ERASE = 5,
    WIFI_NO_IP = 6, WIFI_GATEWAY = 7, INSTALL = 8, ROLLBACK = 9,
MAINTENANCE_CHECK = 10, MAINTENANCE_DOWNLOAD = 11, INSTALLER_UART = 12, INSTALLER_BLE = 13
};

inline const char *label(Cause cause) {
    switch (cause) {
    case Cause::CONSOLE: return "Restart requested through a signed-in web session";
    case Cause::API: return "Restart requested with an API token";
    case Cause::INSTALLER_UART: return "Installer UART restart";
    case Cause::INSTALLER_BLE: return "Restart requested from the paired Dashboard";
    case Cause::MQTT: return "Restart requested over MQTT";
    case Cause::FORGET_WIFI: return "Forget saved Wi-Fi network";
    case Cause::FACTORY_ERASE: return "Factory data erase";
    case Cause::WIFI_NO_IP: return "Wi-Fi recovery: no IP address after reconnect attempts";
    case Cause::WIFI_GATEWAY: return "Wi-Fi recovery: gateway unreachable after reconnect attempts";
    case Cause::INSTALL: return "Install staged controller firmware";
    case Cause::ROLLBACK: return "Roll back trial controller firmware";
    case Cause::MAINTENANCE_CHECK: return "Enter Bluetooth maintenance mode to check for firmware";
    case Cause::MAINTENANCE_DOWNLOAD: return "Enter Bluetooth maintenance mode to download firmware";
    default: return nullptr;
    }
}

struct Record {
    uint64_t rtc_us;
    uint32_t payload;
    uint32_t check;
};
static_assert(sizeof(Record) == 16, "Restart record must fit its reserved RTC memory");

inline uint32_t checksum(uint64_t rtc_us, uint32_t payload) {
    return 0x425a5231u ^ uint32_t(rtc_us) ^ uint32_t(rtc_us >> 32) ^ payload;
}

inline void remember(volatile Record &record, Cause cause, uint8_t target_slot, uint64_t now) {
    const uint32_t payload = uint32_t(target_slot) << 8 | uint8_t(cause);
    record.rtc_us = now;
    record.payload = payload;
    record.check = checksum(now, payload);
}

inline Cause take(volatile Record &record, bool software_reset, uint8_t running_slot, uint64_t now) {
    const uint64_t when = record.rtc_us;
    const uint32_t payload = record.payload, check = record.check;
    record.payload = 0; // Consume on every boot, including panic, watchdog and power-on.
    record.check = 0;
    // Older images cannot consume this record. Accept only the intended slot on an immediate reboot.
    if (!software_reset || payload >> 8 != running_slot || check != checksum(when, payload) ||
        now < when || now - when > 60ULL * 1000000) return Cause::NONE;
    const auto cause = static_cast<Cause>(uint8_t(payload));
    return label(cause) ? cause : Cause::NONE;
}
}
