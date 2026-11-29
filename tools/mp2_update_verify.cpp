// Offline verification of a 563 -> 570 restore. Build instructions in
// docs/mp2-firmware-update.md. No device or serial transport.
#include <cstdio>
#include <cstdlib>
#include "mp2_update_restore.h"

static rvsc::File before, target, result;
static uint8_t bytes[rvsc::MAX_SIZE + 1];

static bool load(const char *path, rvsc::File &file) {
    FILE *input = fopen(path, "rb");
    if (!input) {
        fprintf(stderr, "Cannot open an input file\n");
        return false;
    }
    const size_t count = fread(bytes, 1, sizeof bytes, input);
    const bool valid_size = !ferror(input) && count && count <= rvsc::MAX_SIZE;
    fclose(input);
    char why[128];
    if (!valid_size || !rvsc::parse(bytes, count, file, why, sizeof why)) {
        fprintf(stderr, "Input is unreadable or is not a complete, checksummed single-unit RVSC\n");
        return false;
    }
    return true;
}

int main(int argc, char **argv) {
    if (argc != 4 && argc != 5) {
        fprintf(stderr, "Usage: mp2_update_verify BEFORE_563 DEFAULTS_570 MIGRATED_570 [READBACK_570]\n");
        return EXIT_FAILURE;
    }
    if (!load(argv[1], before) || !load(argv[2], target)) return EXIT_FAILURE;
    for (int i = 3; i < argc; ++i) {
        if (!load(argv[i], result)) return EXIT_FAILURE;
        const char *problem = mp2_update::check_restore(before, target, result);
        if (problem) {
            fprintf(stderr, "%s: %s\n", i == 3 ? "Migration" : "Readback", problem);
            return EXIT_FAILURE;
        }
        printf("%s matches: same unit, 2623570 schema, 192 settings, Assistant state and %d bytes\n",
               i == 3 ? "Migration" : "Readback file", result.assistant_bytes);
    }
    return EXIT_SUCCESS;
}
