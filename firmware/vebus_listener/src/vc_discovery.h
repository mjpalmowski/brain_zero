// Local Wi-Fi discovery for the VictronConnect Remote Console shortcut.
// Public replies contain identity and routing metadata only. No credentials,
// telemetry, settings or write operations go through discovery.
#pragma once
#include "local_network.h"
#include <cstdio>
#include <cstring>

namespace vc_discovery {
struct Identity {
    char address[18]{}, id[13]{}, path[64]{}, suffix[5]{};
    void init(const uint8_t *mac) {
        // A locally administered compatibility ID, never a VRM registration.
        const unsigned first = (mac[0] | 2u) & 254u;
        snprintf(address,sizeof address,"%02X:%02X:%02X:%02X:%02X:%02X",
                 first,mac[1],mac[2],mac[3],mac[4],mac[5]);
        snprintf(id,sizeof id,"%02x%02x%02x%02x%02x%02x",
                 first,mac[1],mac[2],mac[3],mac[4],mac[5]);
        snprintf(suffix,sizeof suffix,"%02X%02X",mac[4],mac[5]);
        snprintf(path,sizeof path,"/com.victronenergy.ccgx.%s.xml",address);
    }
    int response(char *out, size_t size, const char *ip) const {
        return snprintf(out,size,
            "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=60\r\nEXT:\r\n"
            "LOCATION: http://%s:80%s\r\n"
            "SERVER: ESP32/1.0 UPnP/1.0 brain_zero/1.0\r\nST: upnp:rootdevice\r\n"
            "USN: uuid:com.victronenergy.ccgx.%s::upnp:rootdevice\r\n\r\n",ip,path,address);
    }
    int description(char *out,size_t size) const {
        // Compatibility hints for the local GUI path. No MQTT or VRM service.
        return snprintf(out,size,R"XML(<?xml version="1.0" encoding="utf-8"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
<specVersion><major>1</major><minor>0</minor></specVersion><device>
<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>
<friendlyName>brain_zero %s (%s)</friendlyName>
<manufacturer>Farm-Mesh</manufacturer><manufacturerURL>https://brain-zero.com/</manufacturerURL>
<modelName>brain_zero %s</modelName><modelNumber>C003</modelNumber>
<serialNumber>BZ%s</serialNumber><presentationURL>/configure</presentationURL>
<UDN>uuid:com.victronenergy.ccgx.%s</UDN>
<ve:X_VenusVersion xmlns:ve="urn:schemas-victronenergy-com:venusinfo-1">v3.64</ve:X_VenusVersion>
<ve:X_VrmPortalId xmlns:ve="urn:schemas-victronenergy-com:venusinfo-1">%s</ve:X_VrmPortalId>
<ve:X_MqttOnLan xmlns:ve="urn:schemas-victronenergy-com:venusinfo-1">0</ve:X_MqttOnLan>
<ve:X_MqttWssOnLan xmlns:ve="urn:schemas-victronenergy-com:venusinfo-1">0</ve:X_MqttWssOnLan>
</device></root>)XML",suffix,id,suffix,id,address,id);
    }
};

inline bool localPeer(uint32_t ip, uint32_t mask, uint32_t peer) {
    return mask && local_network::private_ip(ip) && local_network::private_ip(peer) &&
           ip != peer && (ip & mask) == (peer & mask) && (peer & ~mask) && (peer | mask) != UINT32_MAX;
}

inline bool search(const char *packet, size_t length) {
    return length < 512 && strlen(packet)==length &&
           !strncmp(packet,"M-SEARCH * HTTP/1.1\r\n",21) &&
           strstr(packet,"upnp:rootdevice") && strstr(packet,"ssdp:discover");
}

// Only the phone that just opened the GUI should transition from / to the
// settings editor. Ordinary dashboard traffic keeps its original route.
struct Launch {
    uint32_t client=0, at=0;
    void note(uint32_t peer,uint32_t now) { client=peer;at=now; }
    bool consume(uint32_t peer,uint32_t now) {
        if (!peer || client!=peer || now-at>=90000) return false;
        client=0;
        return true;
    }
};
} // namespace vc_discovery
