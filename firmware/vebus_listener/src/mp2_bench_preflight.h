#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mp2_bench {
constexpr size_t image_size = 82084;
constexpr char image_digest[] = "e0dd497b75572c9f2f1eee53ad3f70c3024fa55e57d982810e5a3c457c075c98";
inline bool matches_image(size_t size, const uint8_t digest[32]) {
    if (size != image_size) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned i = 0; i < 32; ++i)
        if (digits[digest[i] >> 4] != image_digest[2*i] ||
            digits[digest[i] & 15] != image_digest[2*i+1]) return false;
    return true;
}

// Classify observations only. No outcome grants permission to program.
inline const char *classify(bool identity_current, const char *serial, const uint8_t *id,
                            uint32_t firmware) {
    const uint8_t dummy_id[] = {1, 2, 3, 0x7a};
    if (!identity_current) return "fresh_full_settings_read_required";
    if (strcmp(serial, "HQ00000DUMY") || memcmp(id, dummy_id, sizeof dummy_id))
        return "different_unit";
    if (firmware == 2623570) return "target_booted_check_restore";
    if (firmware == 2623563) return "source_confirmed";
    return "unexpected_firmware";
}
}
