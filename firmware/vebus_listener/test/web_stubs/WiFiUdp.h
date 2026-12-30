#pragma once
// The WebServer harness has no multicast transport. Discovery must stay
// unavailable on first boot, before login and during network setup.
class WiFiUDP {
  public:
    bool beginMulticast(IPAddress, uint16_t) { return false; }
    void stop() {}
    int parsePacket() { return 0; }
    IPAddress remoteIP() const { return IPAddress(); }
    uint16_t remotePort() const { return 0; }
    void flush() {}
    int read(char *, size_t) { return 0; }
    bool beginPacket(IPAddress, uint16_t) { return false; }
    void write(const uint8_t *, size_t) {}
    void endPacket() {}
};
