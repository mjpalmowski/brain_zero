#include <cstdio>
#include "mp2_update_restore.h"

static rvsc::File before, target, result;

static void example(rvsc::File &f, uint32_t firmware) {
    f.firmware = f.schema_firmware = firmware;
    for (unsigned i = 0; i < 4; ++i) f.version[i] = uint8_t(firmware >> (8 * i));
    f.unit_version = 3;
    f.schema_version = 4;
    f.version_bytes = 10;
    f.model = 47;
    const uint8_t info[] = {47,1,1,1,0,0,0,0,0xe0,0};
    memcpy(f.unit_info, info, sizeof info);
    strcpy(f.serial, "BZTEST");
    f.unit_id[0] = 1;
    f.grid_present = true;
    f.grid_len = 1;
    f.assistant_bytes = 2816;
}

int main() {
    example(before, 2623563);
    example(target, 2623570);
    // New defaults can legitimately differ from both our backup and the restore.
    target.settings[4] = 20;
    result = target;
    result.settings[4] = before.settings[4];
    if (mp2_update::check_restore(before, target, result)) return 1;
    const rvsc::File good = result;
#define MUST_REJECT(change) do { result = good; change; \
    if (!mp2_update::check_restore(before, target, result)) { \
        fprintf(stderr, "Unexpectedly accepted: %s\n", #change); return 1; } } while (0)
    MUST_REJECT(result.serial[0]++);
    MUST_REJECT(result.unit_id[0]++);
    MUST_REJECT(result.firmware--);
    MUST_REJECT(result.schema_firmware--);
    MUST_REJECT(result.version[0]++);
    MUST_REJECT(result.unit_info[1] = 2);
    MUST_REJECT(result.unit_info[8] = 0xf0);
    MUST_REJECT(result.grid_len = 0);
    MUST_REJECT(result.grid[0]++);
    MUST_REJECT(result.block[0]++);
    MUST_REJECT(result.access[4]++);
    MUST_REJECT(result.records[4][0]++);
    MUST_REJECT(result.settings[4] = target.settings[4]);
    MUST_REJECT(result.assistants[2815]++);
    MUST_REJECT(result.assistant_bytes--);
    puts("Restore policy checks passed");
}
