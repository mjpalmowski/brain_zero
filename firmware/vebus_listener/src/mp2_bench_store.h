// Bench-only storage on the development spare. The board reserves the first
// two sectors of "spiffs" for factory data. Claim only a completely erased
// region at the far end of the known Rev C layout, identified by our own tag.
#pragma once
#include <algorithm>
#include <esp_partition.h>
#include <mbedtls/sha256.h>
#include "mp2_bench_preflight.h"

namespace mp2_bench {
constexpr size_t sector = 4096;
constexpr size_t payload_span = (image_size + sector - 1) / sector * sector;
constexpr size_t reserve = sector + payload_span;
constexpr char owner_tag[] = "brain_zero bench VFF storage v1";

class Store {
    const esp_partition_t *part = nullptr;
    size_t start = 0;
    bool cached = false;

    bool locate() {
        part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
        if (!part || part->size != 0x180000 || part->address != 0x670000) return false;
        start = part->size - reserve;
        return start >= 2 * sector;
    }
    bool owned() const {
        char tag[sizeof owner_tag];
        return esp_partition_read(part, start, tag, sizeof tag) == ESP_OK &&
               !memcmp(tag, owner_tag, sizeof tag);
    }
public:
    bool verified() {
        if (!locate() || !owned()) return false;
        mbedtls_sha256_context ctx;
        mbedtls_sha256_init(&ctx);
        bool ok = mbedtls_sha256_starts_ret(&ctx, 0) == 0;
        uint8_t buf[512], digest[32];
        for (size_t offset = 0; ok && offset < image_size; offset += sizeof buf) {
            const size_t count = std::min(sizeof buf, image_size - offset);
            ok = esp_partition_read(part, start + sector + offset, buf, count) == ESP_OK &&
                 mbedtls_sha256_update_ret(&ctx, buf, count) == 0;
        }
        ok = ok && mbedtls_sha256_finish_ret(&ctx, digest) == 0 && matches_image(image_size, digest);
        mbedtls_sha256_free(&ctx);
        return ok;
    }
    bool begin() {
        cached = verified();
        if (cached) return true;
        if (!locate()) return false;
        if (!owned()) {
            uint8_t buf[256];
            for (size_t at = 0; at < reserve; at += sizeof buf) {
                if (esp_partition_read(part, start + at, buf, sizeof buf) != ESP_OK) return false;
                for (uint8_t v : buf) if (v != 0xff) return false;
            }
            return esp_partition_write(part, start, owner_tag, sizeof owner_tag) == ESP_OK;
        }
        return esp_partition_erase_range(part, start + sector, payload_span) == ESP_OK;
    }
    bool append(size_t at, const uint8_t *bytes, size_t count) {
        return at <= image_size && count <= image_size - at &&
            (cached || esp_partition_write(part, start + sector + at, bytes, count) == ESP_OK);
    }
};
}
