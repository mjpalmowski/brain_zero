#include "vc_discovery.h"
#include <cassert>

int main() {
    using namespace vc_discovery;
    Identity a,b;
    const uint8_t mac1[]={0x80,0x52,0x11,0x20,0xAB,0x37};
    const uint8_t mac2[]={0x80,0x52,0x11,0x21,0xAB,0x37};
    a.init(mac1); b.init(mac2);
    assert(strcmp(a.id,b.id) && strcmp(a.path,b.path));
    assert(!strcmp(a.suffix,"AB37") && !strcmp(a.id,"82521120ab37"));
    char packet[512],xml[1280];
    assert(a.response(packet,sizeof packet,"192.168.1.4")<int(sizeof packet));
    assert(strstr(packet,"LOCATION: http://192.168.1.4:80/"));
    assert(strstr(packet,a.path) && strstr(packet,a.address));
    assert(a.description(xml,sizeof xml)<int(sizeof xml));
    assert(strstr(xml,"brain_zero AB37") && strstr(xml,"Farm-Mesh"));
    assert(strstr(xml,a.address) && strstr(xml,a.id) && strstr(xml,"<ve:X_MqttOnLan"));
    const char in[]="M-SEARCH * HTTP/1.1\r\nMAN: \"ssdp:discover\"\r\nST: upnp:rootdevice\r\n\r\n";
    assert(search(in,sizeof in-1) && !search(in,sizeof in));
    assert(!search(packet,strlen(packet)));
    const uint32_t ip=0x0401a8c0,mask=0x00ffffff;
    assert(localPeer(ip,mask,0x0501a8c0));
    assert(!localPeer(ip,mask,0x0502a8c0) && !localPeer(ip,mask,ip));
    assert(!localPeer(ip,mask,0xff01a8c0) && !localPeer(ip,mask,0x0001a8c0));
    assert(!localPeer(ip,0,0x0501a8c0) && !localPeer(0x01010101,mask,0x02010101));
    Launch launch;
    assert(!launch.consume(ip,10));
    launch.note(ip,200);
    assert(!launch.consume(ip+1,201) && launch.consume(ip,202) && !launch.consume(ip,203));
    launch.note(ip,500);
    assert(!launch.consume(ip,90500));
    launch.note(ip,UINT32_MAX-1000);
    assert(launch.consume(ip,20));
}
