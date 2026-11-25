#pragma once

// Fixed-size PBKDF2-HMAC-SHA256 for the console's existing 32-byte verifier.
// Keep the HMAC pad states only for the duration of one password check.
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <sha/sha_dma.h>
#include <cstring>

namespace console_password_s3 {
namespace {
struct Scratch {
    alignas(4) uint8_t block[64] = {};
    alignas(4) uint8_t inner[32], outer[32];
    ~Scratch() { mbedtls_platform_zeroize(this, sizeof *this); }
};

// The ESP-IDF SHA driver requires an exclusive lock around state save/restore.
struct ShaLock {
    ShaLock() { esp_sha_acquire_hardware(); }
    ~ShaLock() { esp_sha_release_hardware(); }
};

bool compress(const uint8_t (&block)[64], uint8_t *result, bool first) {
    if (esp_sha_dma(SHA2_256, block, sizeof block, nullptr, 0, first) != 0) return false;
    esp_sha_read_digest_state(SHA2_256, result);
    return true;
}

bool derive(const uint8_t *password, size_t length, const uint8_t (&salt)[16],
            uint32_t rounds, uint8_t (&result)[32]) {
    if (length > 64 || !rounds) return false;
    Scratch s;
    memcpy(s.block, salt, sizeof salt);
    s.block[19] = 1;  // PBKDF2 block index, big endian.
    const auto *sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!sha || mbedtls_md_hmac(sha, password, length, s.block, 20, result) != 0) return false;

    {
        ShaLock lock;
        memset(s.block, 0x36, sizeof s.block);
        for (size_t i = 0; i < length; ++i) s.block[i] ^= password[i];
        if (!compress(s.block, s.inner, true)) return false;
        for (auto &byte : s.block) byte ^= 0x36 ^ 0x5c;
        if (!compress(s.block, s.outer, true)) return false;
    }
    memcpy(s.block, result, sizeof result);
    memset(s.block + 32, 0, 32);
    s.block[32] = 0x80;
    s.block[62] = 3;  // Length of HMAC pad + digest in bits: 768.
    for (uint32_t done = 1; done < rounds;) {
        // Release the shared crypto peripheral regularly for other tasks.
        const uint32_t batch = rounds - done < 128 ? rounds - done : 128;
        ShaLock lock;
        for (uint32_t i = 0; i < batch; ++i) {
            esp_sha_write_digest_state(SHA2_256, s.inner);
            if (!compress(s.block, s.block, false)) return false;
            esp_sha_write_digest_state(SHA2_256, s.outer);
            if (!compress(s.block, s.block, false)) return false;
            for (size_t j = 0; j < sizeof result; ++j) result[j] ^= s.block[j];
        }
        done += batch;
    }
    return true;
}

bool available() {
    // Cross two lock batches. A driver or byte-order mismatch selects mbedTLS.
    static const bool passed = [] {
        constexpr uint8_t password[] = "console self-test";
        constexpr uint8_t salt[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
        constexpr uint8_t expected[] = {
            0xca,0x91,0x20,0xd1,0xbd,0x19,0xaf,0x48,0x3a,0x19,0x5b,0x33,0x5c,0x5f,0x29,0xbd,
            0x29,0x4d,0x8a,0x37,0x16,0x79,0xcd,0xbf,0x94,0xb7,0xb8,0x1c,0xd2,0x54,0x5d,0x30
        };
        uint8_t result[32];
        return derive(password, sizeof password - 1, salt, 257, result) &&
               memcmp(expected, result, sizeof result) == 0;
    }();
    return passed;
}
}
}
