// Native Venus bench test. Pass the 2623570 VFF as the only argument.
#include "mp2_bench_preflight.h"
#include <openssl/sha.h>
#include <cassert>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char **argv) {
    assert(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    assert(input);
    std::vector<uint8_t> image((std::istreambuf_iterator<char>(input)), {});
    assert(image.size() == mp2_bench::image_size);
    uint8_t digest[32];
    assert(SHA256(image.data(), image.size(), digest));
    assert(mp2_bench::matches_image(image.size(), digest));
    assert(!mp2_bench::matches_image(image.size() - 1, digest));
    image.back() ^= 1;
    assert(SHA256(image.data(), image.size(), digest));
    assert(!mp2_bench::matches_image(image.size(), digest));

    const char serial[] = "HQ00000DUMY";
    uint8_t id[] = {1, 2, 3, 0x7a};
    assert(!strcmp(mp2_bench::classify(true, serial, id, 2623563), "source_confirmed"));
    assert(!strcmp(mp2_bench::classify(true, serial, id, 2623570), "target_booted_check_restore"));
    assert(!strcmp(mp2_bench::classify(true, serial, id, 2623558), "unexpected_firmware"));
    assert(!strcmp(mp2_bench::classify(false, serial, id, 2623563), "fresh_full_settings_read_required"));
    assert(!strcmp(mp2_bench::classify(true, "OTHER", id, 2623563), "different_unit"));
    ++id[0];
    assert(!strcmp(mp2_bench::classify(true, serial, id, 2623570), "different_unit"));
}
