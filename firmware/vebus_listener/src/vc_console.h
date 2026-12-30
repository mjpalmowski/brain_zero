#pragma once
#include "vc_discovery.h"
#include <WiFiUdp.h>
#include <esp_system.h>

namespace vc_console {
static vc_discovery::Identity identity;
static vc_discovery::Launch launch;
static WiFiUDP udp;
static bool enabled=false, joined=false;
static uint32_t lastAttempt=0, lastReply=0;
static IPAddress station, netmask;

static const char landing[] PROGMEM =
    "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width'>"
    "<title>brain_zero · Victron GUIv2 compatible</title>"
    "<meta http-equiv=refresh content='0;url=/configure'></head>"
    "<body><a href=/configure>Open brain_zero inverter settings</a></body></html>";

inline void begin(bool preference) {
    uint8_t mac[6];
    if (esp_read_mac(mac,ESP_MAC_WIFI_STA)!=ESP_OK) return;
    identity.init(mac);
    enabled=preference;
}

inline bool allowed(WebServer &server) {
    return enabled && joined && server.client().localIP()==station &&
           vc_discovery::localPeer(station,netmask,server.client().remoteIP());
}

inline void stop() {
    if (joined) udp.stop();
    launch={};
    joined=false;
    lastAttempt=0;
}

inline void tick(uint32_t now, IPAddress ip, bool available) {
    if (!enabled || !available || !local_network::private_ip(ip)) {
        if (joined) stop();
        return;
    }
    if (!joined) {
        if (lastAttempt && now-lastAttempt<10000) return;
        lastAttempt=now;
        station=ip;
        netmask=WiFi.subnetMask();
        joined=udp.beginMulticast(IPAddress(239,255,255,250),1900);
        if (!joined) { udp.stop(); return; }
    }
    // Bound processing to one datagram per pass and one small unicast response
    // per 150 ms. Never route to a caller-supplied address or the setup AP.
    const int size=udp.parsePacket();
    if (size<=0) return;
    const IPAddress peer=udp.remoteIP();
    const uint16_t port=udp.remotePort();
    char buf[512];
    if (!vc_discovery::localPeer(ip,netmask,peer) || port<1024 ||
        size>=int(sizeof buf) || now-lastReply<150) {
        udp.flush();
        return;
    }
    const int n=udp.read(buf,size);
    udp.flush();
    if(n!=size) return;
    buf[n]=0;
    if (!vc_discovery::search(buf,n)) return;
    lastReply=now;
    const int bytes=identity.response(buf,sizeof buf,ip.toString().c_str());
    if (bytes>0 && bytes<int(sizeof buf) && udp.beginPacket(peer,port)) {
        udp.write(reinterpret_cast<const uint8_t *>(buf),bytes);
        udp.endPacket();
    }
}
} // namespace vc_console
