#include "factory_data.h"

#include <esp_partition.h>
#include <nvs_flash.h>

namespace factory_data {
namespace {
constexpr size_t SECTOR = 4096, SIGNED = 118, RECORD = SIGNED + 4;
constexpr uint32_t ERASING = 0x31455a42;  // "BZE1"

const esp_partition_t *partition() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
}
}

bool setup_network(device_settings::Network &out) {
    const esp_partition_t *p = partition();
    uint8_t b[RECORD];
    if (!p || esp_partition_read(p, SECTOR, b, sizeof b) != ESP_OK || memcmp(b, "BZS1", 4)) return false;
    uint32_t sum = 2166136261u, stored;
    for (size_t i = 0; i < SIGNED; ++i) sum = (sum ^ b[i]) * 16777619u;
    memcpy(&stored, b + SIGNED, sizeof stored);
    if (sum != stored) return false;
    device_settings::Network n;
    memcpy(n.ssid, b + 4, sizeof n.ssid);
    memcpy(n.password, b + 4 + sizeof n.ssid, sizeof n.password);
    if (!device_settings::valid(n)) return false;
    out = n;
    return true;
}

bool request_erase() {
    const esp_partition_t *p = partition();
    return p && esp_partition_erase_range(p, 0, SECTOR) == ESP_OK &&
           esp_partition_write(p, 0, &ERASING, sizeof ERASING) == ESP_OK;
}

void resume_erase() {
    const esp_partition_t *p = partition();
    uint32_t mark = 0;
    if (!p || esp_partition_read(p, 0, &mark, sizeof mark) != ESP_OK || mark != ERASING) return;
    // All of NVS (passwords, networks, settings, history, log, the SDK's copies) and the core dump,
    // which is a copy of RAM. The mark goes last: until then every start does the whole erase again.
    bool done = nvs_flash_erase() == ESP_OK;
    const esp_partition_t *dump =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (dump && esp_partition_erase_range(dump, 0, dump->size) != ESP_OK) done = false;
    if (nvs_flash_init() != ESP_OK) done = false;
    if (done) esp_partition_erase_range(p, 0, SECTOR);
}
}
