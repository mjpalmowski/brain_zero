// Built by smartsolar_check.py with simulated GAP, clock, NVS and known AES vectors.
#include "solar_host.h"
#include "smartsolar.h"
#include "smartsolar_ble.h"
#include "smartsolar_mqtt.h"
#include "ha_mqtt.h"
#include <cstdio>
#include <cstring>

using namespace smartsolar;
namespace installer_ble { bool allocated() { return true; } }
int64_t test_us=2000000;
bool active=false, connecting=false;
int (*callback)(ble_gap_event *,void *)=nullptr;
static uint8_t ad[]={2,1,6,23,0xff,0xe1,2,0x10,2,0x42,0xa0,1,0x62,7,0xad,
                     0xce,0xb3,0x7b,0x60,0x5d,0x7e,0x0e,0xe2,0x1b,0x24,0xdf,0x5c};
static void send(unsigned i, unsigned vector) {
    ble_gap_event event{};
    event.type=BLE_GAP_EVENT_DISC;
    event.disc.length_data=sizeof ad;
    event.disc.data=ad;
    event.disc.rssi=-61;
    const uint8_t mac[]={uint8_t(i+1),0xee,0xdd,0xcc,0xbb,0xaa};
    memcpy(event.disc.addr.val,mac,6);
    memcpy(ad+7,vectors[vector].payload,20);
    assert(callback && active);
    callback(&event,nullptr);
}
static void emit(const char *name, bool console=false) {
    char data[2048];
    size_t n=state_json(data,sizeof data,console);
    assert(n>0 && n==strlen(data));
    printf("{\"case\":\"%s\",\"state\":%s}\n",name,data);
}
int main() {
    Preferences store;
    begin(store);
    poll(false);
    assert(!active && enabled_mask()==0);
    Binding b;
    assert(!parse_binding("AA:BB:CC:DD:EE:00","bad",b));
    assert(!parse_binding("AA:BB:CC:DD:EE:GG",vectors[0].keyHex,b));
    assert(!parse_binding("00:00:00:00:00:00",vectors[0].keyHex,b));
    assert(!parse_binding("ff:ff:ff:ff:ff:ff",vectors[0].keyHex,b));
    assert(!parse_binding("aa:bb:cc:dd:ee:01","00000000000000000000000000000000",b));
    assert(parse_binding("aa:bb:cc:dd:ee:01",vectors[0].keyHex,b));
    Packet packet{};
    assert(extract(ad,sizeof ad,packet));
    assert(!memcmp(packet.bytes,vectors[0].payload,20));
    for (size_t i=0;i<sizeof ad;i++) assert(!extract(ad,i,packet));
    assert(!extract(nullptr,1,packet) && !extract(ad,32,packet));
    ad[11]=2; assert(!extract(ad,sizeof ad,packet)); ad[11]=1;
    ad[5]=0; assert(!extract(ad,sizeof ad,packet)); ad[5]=0xe1;
    uint8_t malformed[29]={};
    memcpy(malformed,ad,sizeof ad);
    malformed[27]=3;
    assert(!extract(malformed,sizeof malformed,packet));
    assert(configure(store,4,false,"aa:bb:cc:dd:ee:01",vectors[0].keyHex));
    store.fail=true;
    assert(configure(store,0,false,"aa:bb:cc:dd:ee:01",vectors[0].keyHex));
    assert(enabled_mask()==0);
    store.fail=false;
    for (unsigned i=0;i<4;++i) {
        char address[18];
        snprintf(address,sizeof address,"AA:BB:CC:DD:EE:0%u",i+1);
        assert(!configure(store,i,false,address,vectors[i].keyHex));
    }
    assert(enabled_mask()==15);
    Preferences previous=store;
    previous.len=offsetof(Config,scheduled);
    begin(previous);
    assert(enabled_mask()==15 && !summary().scheduled);
    store.fail=true;
    assert(!set_scheduled(store,true) && !summary().scheduled);
    store.fail=false;
    assert(!summary().scheduled && set_scheduled(store,true) && summary().scheduled);
    assert(configure(store,1,false,"aa:bb:cc:dd:ee:01",vectors[0].keyHex));
    Preferences saved=store;
    assert(!configure(store,1,true,nullptr,nullptr));
    assert(enabled_mask()==13);
    assert(!summary().scheduled);
    begin(saved); // reload persisted slots
    assert(enabled_mask()==15 && summary().scheduled);
    connecting=true; poll(false); assert(!active);
    connecting=false; test_us+=200000; poll(false); assert(active);
    emit("waiting");
    send(8,0); // unknown MAC
    send(0,2); // wrong key hint
    test_us+=200000; poll(false); emit("wrong");
    for (unsigned i=0;i<4;++i) send(i,i);
    test_us+=200000; poll(false); emit("full"); emit("console",true);
    char tiny[12]; assert(!state_json(tiny,sizeof tiny) && !tiny[0]);
    send(2,4); // N/A watts, valid day total
    test_us+=200000; poll(false); emit("partial");
    send(2,5); // implausible voltage
    test_us+=200000; poll(false); emit("invalid");
    send(2,2);
    test_us+=200000; poll(false);
    test_us+=STALE_US;
    for (unsigned i=0;i<3;++i) send(i,6+i);
    send(3,3); // A repeat of the old broadcast must not extend availability.
    test_us+=200000; poll(false); emit("stale");
    send(3,9);
    test_us+=200000; poll(false); emit("restored");
    poll(true); assert(!active);
    test_us+=2000000; poll(false); assert(active);
    active=false; // Interrupted by battery client's connection attempt
    test_us+=2000000; poll(false); assert(active);
    send(0,0);
    assert(!configure(store,0,true,nullptr,nullptr));
    test_us+=200000; poll(false); emit("removed");
    assert(!configure(store,0,false,"AA:BB:CC:DD:EE:06",vectors[0].keyHex));
    test_us+=200000; poll(false); emit("replaced");
    for (unsigned i=0;i<4;++i) assert(!configure(store,i,true,nullptr,nullptr));
    test_us+=200000; poll(false); assert(!active);
    assert(!set_scheduled(store,true));
    emit("empty");
    ha::Settings cfg;
    ha::Ids ids;
    strcpy(ids.url,"http://brain-zero.local/");
    char topic[160],json[2048];
    for (int i=0;i<entity_count();++i) {
        cfg.discovery=true;
        assert(discovery(i,15,cfg,ids,topic,sizeof topic,json,sizeof json));
        printf("{\"topic\":\"%s\",\"config\":%s}\n",topic,json);
        assert(!discovery(i,15,cfg,ids,topic,sizeof topic,tiny,sizeof tiny));
        assert(!discovery(i,15,cfg,ids,topic,2,json,sizeof json));
        assert(discovery(i,1,cfg,ids,topic,sizeof topic,json,sizeof json));
        assert(bool(json[0])==(i<8 || i>=32));
        assert(discovery(i,0,cfg,ids,topic,sizeof topic,json,sizeof json) && !json[0]);
        cfg.discovery=false;
        assert(discovery(i,15,cfg,ids,topic,sizeof topic,json,sizeof json) && !json[0]);
    }
    assert(!discovery(entity_count(),15,cfg,ids,topic,sizeof topic,json,sizeof json));
}
