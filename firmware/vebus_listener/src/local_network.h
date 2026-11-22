// What counts as the local network. HTTP and MQTT are plain text, so both stay on it: the Wi-Fi
// link's WPA2/WPA3 is what protects them.
#pragma once

#include <stdint.h>
#include <string.h>

namespace local_network {

// An IPv4 address as IPAddress holds it: first octet in the low byte.
inline bool private_ip(uint32_t ip) {
    const unsigned a = ip & 255, b = ip >> 8 & 255;
    return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254);
}

inline bool dotted_quad(const char *s, uint32_t &ip) {
    ip = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (*s < '0' || *s > '9' || (*s == '0' && s[1] >= '0' && s[1] <= '9')) return false;  // no octal
        unsigned value = 0;
        while (*s >= '0' && *s <= '9') {
            value = value * 10 + unsigned(*s++ - '0');
            if (value > 255) return false;
        }
        ip |= uint32_t(value) << (8 * i);
        if (i < 3 && *s++ != '.') return false;
    }
    return !*s;
}

// A broker by private address, or by a name that only local DNS or mDNS answers.
inline bool broker(const char *host) {
    uint32_t ip;
    if (dotted_quad(host, ip)) return private_ip(ip);
    char name[64];
    const size_t n = strlen(host);
    if (!n || n >= sizeof name) return false;
    bool letters_first = false, dot = false;
    for (size_t i = 0; i < n; ++i) {
        char c = host[i];
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        const bool letter = c >= 'a' && c <= 'z';
        if (!letter && !(c >= '0' && c <= '9') && c != '-' && c != '.' && c != '_') return false;
        if (!i) letters_first = letter;
        dot |= c == '.';
        name[i] = c;
    }
    name[n] = 0;
    if (!dot) return letters_first;  // not a number standing for an address
    static const char *const SUFFIXES[] = {".local", ".lan", ".home.arpa", ".internal", ".fritz.box"};
    for (const char *suffix : SUFFIXES) {
        const size_t k = strlen(suffix);
        if (n > k && !strcmp(name + n - k, suffix)) return true;
    }
    return false;
}

}  // namespace local_network
