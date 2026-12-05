#ifdef BRAIN_ZERO_INSTALLER
#include "installer_ble.h"
#include "nearby_pairing.h"
#include "installer_files.h"
#include "installer_models.h"
#include "installer_image.h"
#include "firmware_maintenance.h"
#include "settings_access.h"
#include "web.h"
#include "charger_settings.h"
#include "vebus_state.h"
#include <NimBLEDevice.h>
#include <nimble/nimble/host/services/gatt/include/services/gatt/ble_svc_gatt.h>
#include <atomic>
#include <mutex>
#include <memory>
#include <WiFi.h>
#include <esp_wifi.h>

void listener_state(vebus::State &state);
void listener_charger(charger::View &view);
bool listener_charger_read(char *why, size_t cap);
bool listener_charge_power(int watts, int &amps, int64_t &job, char *why, size_t cap);
bool listener_installer_access();
int listener_installer_target();
const char *listener_set_inverter_access(unsigned value);

namespace installer_ble {
namespace {
constexpr char SERVICE[] = "ca810100-8ac4-4b2a-aed8-c935df701900";
constexpr char COMMAND[] = "ca810101-8ac4-4b2a-aed8-c935df701900";
constexpr char LIVE[]    = "ca810102-8ac4-4b2a-aed8-c935df701900";
constexpr char RESULT[]  = "ca810103-8ac4-4b2a-aed8-c935df701900";
constexpr char DETAIL[]  = "ca810104-8ac4-4b2a-aed8-c935df701900";
constexpr char NEARBY[]  = "ca810105-8ac4-4b2a-aed8-c935df701900";
constexpr uint16_t NONE = BLE_HS_CONN_HANDLE_NONE;
enum Op : uint8_t { HELLO=1, CLAIM, COMMIT, READ_CHARGER, SET_POWER, RETURN_TO_SETUP, ALLOW_SETTINGS, ADD_PHONE, FOREGROUND, ENROLL_NEARBY };
constexpr uint32_t FOREGROUND_TIMEOUT_MS=10000;
enum Result : uint8_t { IDLE, WORKING, VERIFIED, REFUSED, UNCONFIRMED };

struct Peer { uint8_t bytes[7]; };
Peer identity(const NimBLEConnInfo &info) {
    const auto a = info.getIdAddress();
    Peer p{};
    memcpy(p.bytes, a.getVal(), 6);
    p.bytes[6] = a.getType();
    return p;
}
bool same(const Peer &a, const Peer &b) { return memcmp(&a,&b,sizeof(Peer))==0; }
struct Message { uint16_t handle; Peer peer; uint8_t len; uint8_t data[installer_files::PACKET]; uint32_t epoch; };
Preferences *settings;
QueueHandle_t inbox;
NimBLEServer *server;
NimBLECharacteristic *live, *result, *detail;
std::atomic<uint32_t> generation{0}, passkey{0};
std::atomic<uint16_t> connection{NONE};
Peer phones[2]{}, candidate{};
uint8_t phoneCount=0;
portMUX_TYPE ownerMux=portMUX_INITIALIZER_UNLOCKED;
bool claimingAllowed=false;
bool remembered(const Peer &peer){
    for(unsigned i=0;i<phoneCount;++i) if(same(phones[i],peer)) return true;
    return false;
}
void allowClaim(bool allow){
    portENTER_CRITICAL(&ownerMux);claimingAllowed=allow;portEXIT_CRITICAL(&ownerMux);
}
std::atomic<bool> ready{false};
bool clientEnrolled=false, preview=false, adding=false, addRequested=false;
uint32_t addUntil=0;
struct PeripheralData {
    std::string radioLabel, busyUuid;
    nearby_pairing::Request request;
    bool nearbyEnabled = false, hadBond = false;
    uint32_t connectedAt = 0;
    char reason[136]{};
    uint8_t token[16]{};
};
std::unique_ptr<PeripheralData> peripheral;
enum class Advertising { Off, Free, Busy };
Advertising advertised=Advertising::Off;
uint16_t client=NONE, sequence=0;
bool foregroundLease=false;
uint32_t foregroundAt=0;
uint32_t window=0, boot=0, tick=0, lastId=0;
Result state=IDLE;
int64_t chargerJob=-1;
int requested=0, expectedAmps=-1;
uint32_t elapsedTarget=0,returnAt=0,framesSent=0,bytesSent=0;

uint16_t u16(const uint8_t *p){return p[0] | uint16_t(p[1])<<8;}
uint32_t u32(const uint8_t *p){return u16(p) | uint32_t(u16(p+2))<<16;}
void put16(uint8_t *p,int v){p[0]=uint8_t(v);p[1]=uint8_t(uint16_t(v)>>8);}
void put32(uint8_t *p,uint32_t v){put16(p,v);put16(p+2,v>>16);}
bool windowOpen(){return window && int32_t(window-millis())>0;}

class ServerEvents : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *s,NimBLEConnInfo &info) override {
        uint16_t free=NONE;
        if(!connection.compare_exchange_strong(free,info.getConnHandle())) { s->disconnect(info.getConnHandle()); return; }
        const bool existingBond=NimBLEDevice::isBonded(info.getIdAddress());
        portENTER_CRITICAL(&ownerMux);
        peripheral->connectedAt=millis();
        peripheral->hadBond=existingBond;
        portEXIT_CRITICAL(&ownerMux);
    }
    void onAuthenticationComplete(NimBLEConnInfo &info) override {
        const Peer p=identity(info);
        portENTER_CRITICAL(&ownerMux);
        // A restored bond can encrypt before the app has sent its nearby request.
        // Dashboard commands still require a saved phone or owner approval.
        const auto &r=peripheral->request;
        const bool approved=r.active(generation.load(),millis()) && r.phase==nearby_pairing::Phase::Approved;
        const bool allowed=claimingAllowed || (peripheral->hadBond && (remembered(p) || peripheral->nearbyEnabled)) || approved;
        portEXIT_CRITICAL(&ownerMux);
        if(!allowed || !info.isAuthenticated()) server->disconnect(info.getConnHandle());
    }
    void onDisconnect(NimBLEServer *,NimBLEConnInfo &info,int) override {
        uint16_t handle=info.getConnHandle();
        if(connection.compare_exchange_strong(handle,NONE)){
            portENTER_CRITICAL(&ownerMux);
            ++generation; peripheral->request={};
            portEXIT_CRITICAL(&ownerMux);
        }
    }
    uint32_t onPassKeyDisplay() override {
        portENTER_CRITICAL(&ownerMux);const bool legacy=claimingAllowed;portEXIT_CRITICAL(&ownerMux);
        return legacy?passkey.load():esp_random()%1000000;
    }
    void onConfirmPassKey(NimBLEConnInfo &info,uint32_t number) override {
        portENTER_CRITICAL(&ownerMux);
        const bool pending=peripheral->nearbyEnabled && connection.load()==info.getConnHandle() &&
            peripheral->request.challenge(generation.load(),millis(),number,false);
        portEXIT_CRITICAL(&ownerMux);
        if(!pending) NimBLEDevice::injectConfirmPasskey(info,false);
    }
} serverEvents;

class NearbyRequests : public NimBLECharacteristicCallbacks {
    void onRead(NimBLECharacteristic *c,NimBLEConnInfo &info) override {
        const auto peer=identity(info);
        portENTER_CRITICAL(&ownerMux);
        const auto &request=peripheral->request;
        const uint8_t status=remembered(peer)?4:phoneCount>=2?5:!peripheral->nearbyEnabled?0:
            request.active(generation.load(),millis())?(request.phase==nearby_pairing::Phase::Approved?3:request.phase==nearby_pairing::Phase::Bonded?6:2):1;
        portEXIT_CRITICAL(&ownerMux);
        c->setValue(&status,1);
    }
    void onWrite(NimBLECharacteristic *c,NimBLEConnInfo &info) override {
        const auto value=c->getValue();
        if(value.size()!=1 || connection.load()!=info.getConnHandle()) return;
        const auto peer=identity(info);
        const uint32_t ticket=esp_random();
        portENTER_CRITICAL(&ownerMux);
        if(peripheral->nearbyEnabled && phoneCount<2 && !remembered(peer))
            peripheral->request.start(generation.load(),millis(),ticket?ticket:1,value.data()[0]);
        portEXIT_CRITICAL(&ownerMux);
    }
} nearbyRequests;

class Commands : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic *c,NimBLEConnInfo &info) override {
        if(!info.isAuthenticated() || !info.isEncrypted() || !info.isBonded() ||
           info.getConnHandle()!=connection.load()) return;
        const auto value=c->getValue();
        if(!value.size() || value.size()>installer_files::PACKET) return;
        Message m{info.getConnHandle(),identity(info),uint8_t(value.size()),{},generation.load()};
        memcpy(m.data,value.data(),m.len);
        // No bus, preferences or blocking phone operation in a radio callback.
        if(xQueueSend(inbox,&m,0)!=pdTRUE) server->disconnect(m.handle);
        vebus::erase_secret(m.data,m.len);c->setValue("");
    }
} commands;

bool register_services() {
    if(!peripheral) peripheral.reset(new(std::nothrow) PeripheralData());
    if(!peripheral) return false;
    if(!inbox) inbox=xQueueCreate(4,sizeof(Message));
    if(!inbox) return false;
    NimBLEDevice::setSecurityAuth(true,true,true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
    server=NimBLEDevice::createServer();
    if(!server) return false;
    server->setCallbacks(&serverEvents,false);
    auto *service=server->createService(SERVICE);
    if(!service) return false;
    auto *cmd=service->createCharacteristic(COMMAND,NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_AUTHEN,installer_files::PACKET);
    live=service->createCharacteristic(LIVE,NIMBLE_PROPERTY::NOTIFY,20);
    result=service->createCharacteristic(RESULT,NIMBLE_PROPERTY::NOTIFY,installer_files::PACKET);
    detail=service->createCharacteristic(DETAIL,NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_AUTHEN,136);
    auto *nearby=service->createCharacteristic(NEARBY,NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE,1);
    if(!cmd || !live || !result || !detail || !nearby) return false;
    nearby->setCallbacks(&nearbyRequests);
    cmd->setCallbacks(&commands);
    std::string label=NimBLEDevice::getAddress().toString();
    label.erase(std::remove(label.begin(),label.end(),':'),label.end());
    peripheral->radioLabel="BZ-"+label;
    peripheral->busyUuid="ca8101ff-8ac4-4b2a-aed8-"+label;
    if(!service->start()) return false;
    server->start();
    if(!cmd->getHandle() || !nearby->getHandle()) return false;
    // Bonded clients can retain their old attribute table across firmware
    // updates. NimBLE queues this indication for offline subscribers too.
    constexpr uint8_t schema=1;
    if(settings && settings->getUChar("ble-schema",0)!=schema){
        ble_svc_gatt_changed(1,UINT16_MAX);
        settings->putUChar("ble-schema",schema);
    }
    return true;
}
bool advertise(){
    auto *adv=NimBLEDevice::getAdvertising();
    const bool occupied=connection.load()!=NONE;
    const Advertising want=occupied?Advertising::Busy:
        (windowOpen() || peripheral->nearbyEnabled || (phoneCount && !adding))?Advertising::Free:Advertising::Off;
    if(want==advertised && adv->isAdvertising()==(want!=Advertising::Off)) return true;
    if(adv->isAdvertising() && !adv->stop()) return false;
    advertised=Advertising::Off;
    if(want==Advertising::Off) return true;
    adv->clearData();
    adv->enableScanResponse(!occupied);
    if(!adv->setConnectableMode(occupied?BLE_GAP_CONN_MODE_NON:BLE_GAP_CONN_MODE_UND) ||
       !adv->addServiceUUID(NimBLEUUID(occupied?peripheral->busyUuid.c_str():SERVICE)) ||
       (!occupied && !adv->setName(peripheral->radioLabel)) || !adv->start()) return false;
    advertised=want;
    return true;
}
void sendResult(){
    if(client==NONE || client!=connection.load()) return;
    uint8_t p[18]={1,uint8_t(state),uint8_t(clientEnrolled)};
    put32(p+3,boot);put32(p+7,lastId);put16(p+11,requested);put16(p+13,expectedAmps);
    put16(p+15,listener_installer_target());p[17]=(preview?1:0) | (returnAt?2:0) | 4 | 8 |
        (clientEnrolled && phoneCount<2?16:0) | (returnAt && addRequested?32:0) | 64;
    detail->setValue(reinterpret_cast<const uint8_t*>(peripheral->reason),strlen(peripheral->reason));
    if(result->notify(p,sizeof p,client)) bytesSent+=sizeof p;
}
int sample(const vebus::Reading &r,int64_t now,int scale,int missing,int64_t age){
    if(r.t<0 || now<r.t || now-r.t>age || !isfinite(r.v)) return missing;
    return constrain(lroundf(r.v*scale),-32767L,32767L);
}
bool freshCurrent(const charger::View &c) {
    const auto &p=c.status.parameter[charger::CURRENT];
    return p.known && p.read_at>=0 && c.now>=p.read_at && c.now-p.read_at<120000000;
}
void overview(const charger::View &c){
    if(client==NONE || client!=connection.load()) return;
    vebus::State s; listener_state(s);
    const int64_t now=esp_timer_get_time();
    const int maxW=charger::power_limit(c);
    const bool fresh=freshCurrent(c);
    const bool access=listener_installer_access();
    uint8_t p[20]={1,uint8_t((clientEnrolled?1:0) | (c.available && fresh && maxW>=0 && access?2:0) |
        (c.status.active()?4:0) | (access?8:0))};
    put16(p+2,++sequence);put32(p+4,boot);
    put16(p+8,sample(s.bat_v,now,100,-32768,5000000));
    put16(p+10,sample(s.soc,now,10,-32768,15000000));
    put16(p+12,sample(s.acin_w,now,1,-32768,5000000));
    put16(p+14,sample(s.acout_w,now,1,-32768,5000000));
    put16(p+16,fresh?c.status.parameter[0].raw:-1);put16(p+18,maxW);
    if(live->notify(p,sizeof p,client)){++framesSent;bytesSent+=sizeof p;}
}
bool savePhone(const Peer &peer){
    if(remembered(peer)) return true;
    if(phoneCount>=2) return false;
    Peer updated[2];memcpy(updated,phones,sizeof phones);updated[phoneCount]=peer;
    const size_t bytes=(phoneCount+1)*sizeof(Peer);
    if(settings->putBytes("ble-phone",updated,bytes)!=bytes) return false;
    portENTER_CRITICAL(&ownerMux);
    memcpy(phones,updated,sizeof phones);++phoneCount;
    portEXIT_CRITICAL(&ownerMux);
    return true;
}
void command(const Message &m){
    if(m.epoch!=generation.load() || m.handle!=connection.load()) return;
    const auto op=m.data[0];
    bool known=remembered(m.peer);
    // This opcode only reaches the loop through the authenticated, encrypted
    // and bonded command characteristic. A public discovery write cannot enroll.
    if(!known && op==ENROLL_NEARBY && m.len==5){
        portENTER_CRITICAL(&ownerMux);
        auto &r=peripheral->request;
        const bool matching=peripheral->nearbyEnabled && r.active(m.epoch,millis());
        const bool approved=matching && r.phase==nearby_pairing::Phase::Approved;
        if(matching && !approved) r.challenge(m.epoch,millis(),u32(m.data+1),true);
        portEXIT_CRITICAL(&ownerMux);
        if(!approved) return;
        known=savePhone(m.peer);
        portENTER_CRITICAL(&ownerMux);peripheral->request={};portEXIT_CRITICAL(&ownerMux);
        if(!known){server->disconnect(m.handle);return;}
    }
    if(op==CLAIM && m.len==17 && windowOpen() && !memcmp(m.data+1,peripheral->token,16)){
        candidate=m.peer;preview=true;client=m.handle;
    } else if(!known && !(preview && windowOpen() && same(candidate,m.peer))) return;
    clientEnrolled=known && !preview;
    client=m.handle;
    if(op==COMMIT && m.len==7 && preview && windowOpen() && u32(m.data+1)==boot &&
       uint16_t(sequence-u16(m.data+5))<=5){
        if(savePhone(candidate)){
            allowClaim(false);
            clientEnrolled=true;preview=false;adding=false;window=0;memset(peripheral->token,0,sizeof peripheral->token);
            NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
        } else snprintf(peripheral->reason,sizeof peripheral->reason,"Phone could not be saved. Try setup again.");
    }
    if(!clientEnrolled){sendResult();tick=millis()-1000;return;}
    if(op==FOREGROUND && m.len==1){
        foregroundLease=true;foregroundAt=millis();return;
    }
    // Active file transfers and Dashboard requests also prove the app is running.
    if(foregroundLease)foregroundAt=millis();
    if(op>=installer_image::DATA && op<=installer_image::CANCEL && !returnAt){
        installer_image::command(m.data,m.len,client,server->getPeerMTU(client),*result);
        return;
    }
    if(op>=installer_models::SELECT && op<=installer_models::FETCH && !returnAt){
        installer_models::command(m.data,m.len,client,server->getPeerMTU(client),boot,*result);
        return;
    }
    if(op>=installer_files::FIRST && op<=installer_files::LAST && !returnAt){
        installer_files::command(m.data,m.len,client,server->getPeerMTU(client),*result,m.peer.bytes);
        return;
    }
    if((op==RETURN_TO_SETUP || (op==ADD_PHONE && phoneCount<2)) && m.len==1 && state!=WORKING && !installer_files::applying()){
        addRequested=op==ADD_PHONE;
        returnAt=millis()+350;
        sendResult();
        return;
    }
    if(returnAt) return;
    if(op==ALLOW_SETTINGS && m.len==1 && !listener_installer_access()){
        const char *error=listener_set_inverter_access(1); // Requester::Access::SETTINGS
        snprintf(peripheral->reason,sizeof peripheral->reason,"%s",error?error:"");
    }
    if(op==READ_CHARGER && m.len==1 && state!=WORKING){
        char message[sizeof peripheral->reason]{};
        if(!listener_charger_read(message,sizeof message)) snprintf(peripheral->reason,sizeof peripheral->reason,"%s",message);
    }
    if(op==SET_POWER && m.len==13 && state!=WORKING && u32(m.data+1)==boot &&
       lastId!=UINT32_MAX && u32(m.data+5)==lastId+1){
        lastId++; requested=u16(m.data+9);expectedAmps=-1;peripheral->reason[0]=0;
        charger::View c;listener_charger(c);
        if(!freshCurrent(c) || u16(m.data+11)!=c.status.parameter[0].raw){
            state=REFUSED;snprintf(peripheral->reason,sizeof peripheral->reason,"Charger settings changed. Read them again.");
        } else if(listener_charge_power(requested,expectedAmps,chargerJob,peripheral->reason,sizeof peripheral->reason)){
            state=WORKING;elapsedTarget=millis();
        } else state=REFUSED;
    }
    sendResult();tick=millis()-1000;
}
} // namespace

bool init_host() {
    static std::mutex lock;
    std::lock_guard<std::mutex> guard(lock);
    // Both BLE roles enter here before their first GAP procedure. Initial
    // radio setup can fail while Wi-Fi starts. Retry the power check, then
    // register the GATT database exactly once before any battery can connect.
    static bool registered=false;
    if(registered) return true;
    constexpr int8_t maxDbm=6;
    if(!NimBLEDevice::init("brain_zero") || !NimBLEDevice::setPower(maxDbm) ||
       NimBLEDevice::getPower(NimBLETxPowerType::Advertise)>maxDbm ||
       NimBLEDevice::getPower(NimBLETxPowerType::Scan)>maxDbm ||
       NimBLEDevice::getPower(NimBLETxPowerType::Connection)>maxDbm) return false;
    ready.store(register_services());
    registered=true;
    // A peripheral allocation failure must not disable battery monitoring.
    return true;
}
void begin(Preferences &prefs,bool claimed){
    settings=&prefs;boot=esp_random();
    const size_t size=prefs.getBytesLength("ble-phone");
    if((size==sizeof(Peer) || size==sizeof phones) && prefs.getBytes("ble-phone",phones,size)==size)
        phoneCount=size/sizeof(Peer);
    if(!claimed) forget();
    // createServer resets NimBLE's GATT table. Register it before main starts
    // the battery central, including on controllers with zero installer phones.
    // A live central connection or scan makes the GATT database immutable.
    if(!firmware_maintenance::state().active()) init_host();
}
bool allocated(){return NimBLEDevice::isInitialized();}
bool selected(){return phoneCount && ready && !adding;}
void describe(char *out,size_t size){
    uint32_t full,wire;installer_models::counters(full,wire);
    snprintf(out,size,"mode=%s phone=%s phones=%u gatt=%s nearby=%u adv=%u frames=%lu bytes=%lu heap=%u minimum=%u largest=%u loop_stack_min=%u model_full=%lu model_wire=%lu",
        selected()?"bluetooth":"setup",client!=NONE?"connected":"disconnected",unsigned(phoneCount),ready?"ready":"waiting",unsigned(ready && peripheral->nearbyEnabled),unsigned(advertised),(unsigned long)framesSent,
        (unsigned long)bytesSent,ESP.getFreeHeap(),ESP.getMinFreeHeap(),ESP.getMaxAllocHeap(),
        unsigned(uxTaskGetStackHighWaterMark(nullptr)),(unsigned long)full,(unsigned long)wire);
}
bool forget(){
    if(settings && settings->isKey("ble-phone") && !settings->remove("ble-phone")) return false;
    installer_files::reset();installer_models::reset();installer_image::reset();
    portENTER_CRITICAL(&ownerMux);phoneCount=0;claimingAllowed=false;portEXIT_CRITICAL(&ownerMux);
    clientEnrolled=false;foregroundLease=false;adding=false;preview=false;client=NONE;window=0;
    if(ready){
        portENTER_CRITICAL(&ownerMux);peripheral->request={};peripheral->nearbyEnabled=false;portEXIT_CRITICAL(&ownerMux);
        memset(peripheral->token,0,sizeof peripheral->token);
    }
    if(ready){
        NimBLEDevice::getAdvertising()->stop();
        if(connection.load()!=NONE) server->disconnect(connection.load());
    }
    return true;
}
bool add_phone(){
    if(phoneCount!=1 || !ready || installer_files::applying()) return false;
    adding=true;addUntil=millis()+180000;
    if(connection.load()!=NONE) server->disconnect(connection.load());
    return true;
}
bool can_invite(){return !phoneCount || (phoneCount == 1 && ready && !installer_files::applying() && state != WORKING);}
void close_invitation(){
    allowClaim(false);
    adding=false;window=0;preview=false;
    if(ready) memset(peripheral->token,0,sizeof peripheral->token);
    if(ready && !clientEnrolled && connection.load()!=NONE) server->disconnect(connection.load());
    if(ready) NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
}
bool open_window(String &reply){
    if(firmware_maintenance::state().active() || (phoneCount && (!adding || phoneCount>=2))) return false;
    WiFi.setSleep(WIFI_PS_MIN_MODEM); // Arduino returns false when already set
    wifi_ps_type_t sleep=WIFI_PS_NONE;
    if(esp_wifi_get_ps(&sleep)!=ESP_OK || sleep!=WIFI_PS_MIN_MODEM || !ready) return false;
    if(!windowOpen()){
        portENTER_CRITICAL(&ownerMux);
        peripheral->nearbyEnabled=false;peripheral->request={};
        portEXIT_CRITICAL(&ownerMux);
        NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
        preview=false;client=NONE;esp_fill_random(peripheral->token,sizeof peripheral->token);
        passkey=100000+esp_random()%900000;
        NimBLEDevice::setSecurityPasskey(passkey.load());
    }
    window=millis()+120000;
    if(adding)addUntil=window;
    allowClaim(true);
    if(!advertise()) return false;
    char hex[33];for(unsigned i=0;i<16;i++) snprintf(hex+i*2,3,"%02x",peripheral->token[i]);
    char json[160];snprintf(json,sizeof json,"{\"id\":\"%s\",\"pin\":\"%06lu\",\"claim\":\"%s\"}",
        NimBLEDevice::getAddress().toString().c_str(),(unsigned long)passkey.load(),hex);
    reply=json;return true;
}
void nearby_status(char *out,size_t size){
    nearby_pairing::Request r;
    if(ready){portENTER_CRITICAL(&ownerMux);r=peripheral->request;portEXIT_CRITICAL(&ownerMux);}
    if(!r.active(generation.load(),millis()) || !r.comparing()){snprintf(out,size,"{\"pending\":false}");return;}
    snprintf(out,size,"{\"pending\":true,\"phone\":\"%s\",\"code\":\"%06lu\",\"id\":\"%08lx\"}",
        r.platform==2?"iPhone":"Android",(unsigned long)r.number,(unsigned long)r.id);
}
bool nearby_matches(const String &id){
    if(!ready) return false;
    portENTER_CRITICAL(&ownerMux);
    const auto r=peripheral->request;
    portEXIT_CRITICAL(&ownerMux);
    char expected[9];snprintf(expected,sizeof expected,"%08lx",(unsigned long)r.id);
    return r.active(generation.load(),millis()) && r.comparing() && id==expected;
}
bool decide_nearby(const String &id,bool approve){
    if(!ready || !peripheral) return false;
    const uint16_t handle=connection.load();if(handle==NONE) return false;
    const auto info=server->getPeerInfoByHandle(handle);
    portENTER_CRITICAL(&ownerMux);
    auto &r=peripheral->request;
    char expected[9];snprintf(expected,sizeof expected,"%08lx",(unsigned long)r.id);
    const bool valid=peripheral->nearbyEnabled && handle==connection.load() && info.getConnHandle()==handle &&
        r.active(generation.load(),millis()) && r.comparing() && id==expected;
    const bool numeric=r.phase==nearby_pairing::Phase::Compare;
    if(valid){
        if(approve) r.approve(generation.load(),millis(),r.id);
        else r={};
    }
    portEXIT_CRITICAL(&ownerMux);
    if(!valid) return false;
    if(numeric && !NimBLEDevice::injectConfirmPasskey(info,approve)){
        portENTER_CRITICAL(&ownerMux);peripheral->request={};portEXIT_CRITICAL(&ownerMux);
        server->disconnect(handle);return false;
    }
    if(!approve) server->disconnect(handle);
    return true;
}
void poll(bool owner_reachable){
    if(!ready){
        if((!owner_reachable && !phoneCount) || firmware_maintenance::state().active() || millis()-tick<1000) return;
        tick=millis();
        init_host();
        if(!ready) return;
    }
    if(returnAt && int32_t(millis()-returnAt)>=0){
        returnAt=0;
        if(!web::installer_setup(addRequested))snprintf(peripheral->reason,sizeof peripheral->reason,"Setup Wi-Fi could not start. Use installer setup on USB.");
        addRequested=false;
        return;
    }
    static uint32_t seenGeneration=0;
    if(seenGeneration!=generation.load()){
        installer_models::reset();installer_image::reset();seenGeneration=generation.load();client=NONE;clientEnrolled=false;foregroundLease=false;preview=false;detail->setValue("");
    }
    if((window && !windowOpen()) || (adding && int32_t(millis()-addUntil)>=0)){
        close_invitation();
    }
    const auto now=millis();
    portENTER_CRITICAL(&ownerMux);
    peripheral->nearbyEnabled=owner_reachable && !window && !adding && phoneCount<2;
    auto &r=peripheral->request;
    const bool expired=r.phase!=nearby_pairing::Phase::Idle &&
        (!peripheral->nearbyEnabled || !r.active(generation.load(),now));
    if(expired) r={};
    const bool idle=r.phase==nearby_pairing::Phase::Idle && !window &&
        client==NONE && uint32_t(now-peripheral->connectedAt)>10000;
    const auto handle=connection.load();
    portEXIT_CRITICAL(&ownerMux);
    if(handle!=NONE && (expired || idle)) server->disconnect(handle);
    advertise();
    Message m;
    installer_files::expire();installer_image::expire();
    if(xQueueReceive(inbox,&m,0)){command(m);vebus::erase_secret(m.data,m.len);}
    if(foregroundLease && client!=NONE && client==connection.load() && millis()-foregroundAt>=FOREGROUND_TIMEOUT_MS){
        if(server->disconnect(client))foregroundLease=false;
        return;
    }
    if((client==NONE && state!=WORKING) || millis()-tick<1000) return;
    tick=millis();
    charger::View c;listener_charger(c);
    if(state==WORKING){
        const auto &s=c.status;
        if(s.started==chargerJob && !s.active()){
            state=s.stage==charger::Stage::DONE && s.saving && s.verified[0] && s.parameter[0].known &&
                s.parameter[0].raw==expectedAmps ? VERIFIED:UNCONFIRMED;
            snprintf(peripheral->reason,sizeof peripheral->reason,"%s",s.message);
        } else if(s.started!=chargerJob || millis()-elapsedTarget>120000) {
            state=UNCONFIRMED;snprintf(peripheral->reason,sizeof peripheral->reason,"Read the inverter again to check its setting.");
        }
    }
    overview(c);sendResult();
}
} // namespace installer_ble
#endif
