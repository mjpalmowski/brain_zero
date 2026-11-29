#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "vebus_state.h"

namespace bus_recorder {
// A browser drains the window while it runs. The bus task only copies into RAM.
constexpr size_t CAPACITY = 256, BATCH = 64;
constexpr int64_t DURATION_US = 60000000;
struct Row {
    uint32_t offset_us;
    uint16_t wire_bytes;
    uint8_t addr0, addr1, type, sequence, telemetry_bytes, telemetry[16];
};
struct Page { uint32_t first, next, total; bool finished; };
class Session {
public:
    Row *rows = nullptr;
    int64_t start = 0;
    uint32_t total = 0, id = 0;
    void observe(const uint8_t *raw, size_t n, int64_t at) {
        if (!rows || at < start || at - start >= DURATION_US || n < 6 ||
            (raw[2] != 0xFD && raw[2] != 0xFE) || !vebus::checksum_ok(raw,n)) return;
        Row &row = rows[total++ % CAPACITY];
        row.offset_us = uint32_t(at - start);
        row.wire_bytes = uint16_t(n);
        row.addr0 = raw[0]; row.addr1 = raw[1]; row.type = raw[2]; row.sequence = raw[3] & 0x7f;
        row.telemetry_bytes = 0;
        // Store only the known fields of ordinary Multi broadcasts. All other
        // normal frames keep their timing and header, including master requests.
        if (raw[0] != 0x83 || raw[1] != 0x83 || raw[2] != 0xFE) return;
        uint8_t data[16];
        size_t count = vebus::payload_of(raw,n,data,sizeof data);
        if (!count) return;
        size_t keep = 0;
        switch (data[0]) {
        case 0xE4: keep = 14; break;  // AC frequency and DC voltage
        case 0x41: keep = 13; break;  // LEDs and current limits
        case 0x20: if (count >= 6 && (data[5] == 0x0c || data[5] == 0x08)) keep = 14; break;
        case 0x70: if (count >= 8 && data[4] == 0xbc && data[5] == 2) keep = 8; break;
        case 0x80: if (count >= 7 && data[1] == 0x80 && (data[2]&0xfe) == 0x12 && data[4] == 0x80) keep = 7; break;
        }
        if (keep && count >= keep) {
            memcpy(row.telemetry, data, keep);
            row.telemetry_bytes = uint8_t(keep);
        }
    }
    Page read(uint32_t cursor, int64_t now, Row *out) const {
        uint32_t first = total > CAPACITY ? total - CAPACITY : 0;
        if (cursor > first) first = cursor;
        uint32_t count = total - first;
        if (count > BATCH) count = BATCH;
        for (uint32_t i = 0; i < count; ++i) out[i] = rows[(first+i)%CAPACITY];
        return {first, first+count, total, now-start >= DURATION_US};
    }
};
int begin(uint32_t &id);
bool read(uint32_t id, uint32_t cursor, Page &page, Row *out);
}
