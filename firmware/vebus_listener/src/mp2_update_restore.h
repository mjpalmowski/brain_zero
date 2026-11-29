// File checks for the replayed, single-unit 2623563 -> 2623570 migration.
// Called on parsed RVSCs. Live identity, freshness and image provenance must be
// established by the acquisition path. No VE.Bus transport or flash commands.
#pragma once

#include <cstring>
#include "rvsc.h"

namespace mp2_update {

inline bool expected_export(const rvsc::File &f, uint32_t firmware) {
    const uint8_t topology[] = {47, 1, 1, 1, 0, 0, 0, 0};
    const uint8_t zero_id[4] = {};
    const uint8_t expected_version[] = {uint8_t(firmware), uint8_t(firmware >> 8),
                                        uint8_t(firmware >> 16), uint8_t(firmware >> 24)};
    return f.firmware == firmware && f.schema_firmware == firmware &&
           f.version_bytes == 10 && !memcmp(f.version, expected_version, 4) &&
           f.unit_version == 3 && f.schema_version == 4 && f.model == topology[0] &&
           !memcmp(f.unit_info, topology, sizeof topology) && f.unit_info[9] == 0 &&
           (f.unit_info[8] == 0xe0 || f.unit_info[8] == 0xf0) &&
           memcmp(f.unit_id, zero_id, sizeof zero_id) && f.serial[0] &&
           f.grid_present && f.grid_len > 0 && f.assistant_bytes == 2816;
}

// Validate the converted file before restore, then repeat with a fresh download.
// The target supplies its schema. The original backup supplies the intended state.
inline const char *check_restore(const rvsc::File &before, const rvsc::File &target,
                                 const rvsc::File &observed) {
    if (!expected_export(before, 2623563)) return "Expected a standalone 2623563 backup";
    if (!expected_export(target, 2623570) || !expected_export(observed, 2623570))
        return "Expected a standalone 2623570 template and result";
    if (memcmp(before.unit_id, target.unit_id, sizeof before.unit_id) ||
        memcmp(before.unit_id, observed.unit_id, sizeof before.unit_id) ||
        memcmp(before.serial, target.serial, sizeof before.serial) ||
        memcmp(before.serial, observed.serial, sizeof before.serial))
        return "The exports identify different inverters";
    if (memcmp(target.records, observed.records, sizeof target.records) ||
        memcmp(target.block, observed.block, sizeof target.block) ||
        memcmp(target.access, observed.access, sizeof target.access) ||
        target.grid_len != observed.grid_len || memcmp(target.grid, observed.grid, target.grid_len) ||
        memcmp(target.version, observed.version, sizeof target.version) ||
        memcmp(target.unit_const, observed.unit_const, sizeof target.unit_const))
        return "The result disagrees with the target firmware descriptors or unit header";
    if (memcmp(before.settings, observed.settings, sizeof before.settings))
        return "Saved inverter setting words differ from the backup";
    if (before.unit_info[8] != observed.unit_info[8])
        return "The Assistant enable state differs from the backup";
    if (memcmp(before.assistants, observed.assistants, before.assistant_bytes))
        return "The stored Assistant differs from the backup";
    return nullptr;
}

}  // namespace mp2_update
