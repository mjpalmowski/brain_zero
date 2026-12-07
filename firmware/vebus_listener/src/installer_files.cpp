#ifdef BRAIN_ZERO_INSTALLER
#include "installer_files.h"
#include "rvsc.h"
#include "mqtt_link.h"
#include "security_log.h"
#include "web.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <memory>
#include <esp_rom_crc.h>

bool listener_settings_read(bool inspection);
size_t listener_build_settings_file(uint8_t *,size_t,char *,size_t,const char **);
bool listener_upload_load(const uint8_t *,size_t,const char *,char *,size_t);
bool listener_upload_start(char *,size_t,bool);
void listener_upload_clear();
void listener_installer_read_state(bool &active,bool &done);

namespace installer_files {
namespace {
enum Op { READ=FIRST, STATUS, FETCH, UPLOAD, PUT, STAGE, APPLY, CLOSE };
enum Phase { EMPTY, READING, DOWNLOAD, RECEIVING, STAGED, APPLYING, DONE, FAILED };
Phase phase=EMPTY;
uint8_t transferPhone[7]{};
uint32_t transfer=0, checksum=0, touched=0;
uint16_t size=0, used=0;
size_t capacity=0;
std::unique_ptr<uint8_t[]> file;
bool checked=false, compatible=false;
uint16_t changes=0;
uint8_t flags=0;
char message[100]{};
uint16_t get16(const uint8_t *p){return p[0] | uint16_t(p[1])<<8;}
uint32_t get32(const uint8_t *p){return get16(p) | uint32_t(get16(p+2))<<16;}
void put16(uint8_t *p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
void put32(uint8_t *p,uint32_t v){put16(p,v);put16(p+2,v>>16);}
void releaseBytes(){
    if(file) vebus::erase_secret(file.get(),capacity);
    file.reset();capacity=0;
}
void fail(const char *why){
    phase=FAILED;releaseBytes();snprintf(message,sizeof message,"%s",why);
}
bool allocate(size_t wanted){
    file.reset(new(std::nothrow) uint8_t[wanted]);
    if(!file){fail("Insufficient memory for settings file");return false;}
    capacity=wanted;return true;
}
void refresh(){
    if(phase==READING){
        bool active=false,done=false;listener_installer_read_state(active,done);
        if(active)return;
        if(!done){fail("Inverter read did not complete");return;}
        char serial[16]{};const char *why=nullptr;
        const auto needed=listener_build_settings_file(nullptr,rvsc::MAX_SIZE,serial,sizeof serial,&why);
        if(!needed){fail(why?why:"Incomplete inverter settings");return;}
        if(!allocate(needed))return;
        size=listener_build_settings_file(file.get(),capacity,serial,sizeof serial,&why);
        if(!size){fail(why?why:"Incomplete inverter settings");return;}
        checksum=esp_rom_crc32_le(0,file.get(),size);phase=DOWNLOAD;
    }else if(phase==STAGED || phase==APPLYING){
        const auto &v=web::settings_upload_view();
        if(phase==APPLYING){
            if(!strcmp(v.state,"done"))phase=DONE;
            else if(!strcmp(v.state,"failed"))fail(v.message);
        }else{
            checked=v.checked;compatible=v.check_ok;changes=v.settings;
            flags=(v.assistants?1:0)|(v.restart_required?2:0)|(v.protected_changes?4:0);
            if(checked && !compatible) snprintf(message,sizeof message,"%s",v.check_why);
        }
    }
}
}
bool transferring(){
    // A lost phone can resume from its offset for three minutes. Resume telemetry sooner.
    return (phase==RECEIVING || phase==DOWNLOAD) && millis()-touched<3000;
}
bool applying(){return phase==APPLYING;}
void reset(){
    releaseBytes();
    if(phase==STAGED || phase==APPLYING || phase==DONE || phase==FAILED)listener_upload_clear();
    phase=EMPTY;transfer=0;size=used=changes=0;flags=0;checked=compatible=false;message[0]=0;
}
void expire(){
    if(!transfer || millis()-touched<180000)return;
    if(applying()){refresh();if(applying()){touched=millis()-175000;return;}}
    reset();
}
void command(const uint8_t *p,unsigned n,uint16_t client,unsigned mtu,NimBLECharacteristic &reply,
             const uint8_t (&phone)[7]){
    if(n<5 || mtu<23)return;
    const unsigned maxPayload=std::min<unsigned>(mtu-3,PACKET);
    uint8_t out[PACKET]={p[0]};memcpy(out+1,p+1,4);
    const auto id=get32(p+1);
    auto error=[&](const char *why,uint8_t code=255){
        out[5]=code;const size_t len=std::min<size_t>(strlen(why),maxPayload-6);
        memcpy(out+6,why,len);reply.notify(out,len+6,client);
    };
    if(!id){error("Invalid transfer");return;}
    // The same phone can resume after a disconnect. A different phone starts its own transfer.
    if(transfer && memcmp(transferPhone,phone,sizeof transferPhone)!=0){
        refresh();
        if(applying()){error("Inverter write in progress");return;}
        reset();
    }
    if(p[0]==READ || p[0]==UPLOAD){
        if(id!=transfer){
            refresh();
            if(applying()){error("Inverter write in progress");return;}
            if(p[0]==UPLOAD && (n!=11 || get16(p+5)==0 || get16(p+5)>rvsc::MAX_SIZE)){error("Invalid file size");return;}
            if(p[0]==READ && n!=5){error("Invalid read");return;}
            reset();memcpy(transferPhone,phone,sizeof transferPhone);transfer=id;touched=millis();
            mqtt_link::pause_for_settings();
            if(p[0]==READ){
                if(listener_settings_read(false))phase=READING;else fail("Inverter busy. Retry the read.");
            }else{
                size=get16(p+5);checksum=get32(p+7);
                if(allocate(size))phase=RECEIVING;
            }
        }
    }
    if(transfer!=id){error("Transfer expired. Start again.",254);return;}
    touched=millis();
    if((p[0]==FETCH && phase==DOWNLOAD) || (p[0]==PUT && phase==RECEIVING))mqtt_link::pause_for_settings();
    if(p[0]==STATUS)refresh();
    if(p[0]==FETCH){
        if(phase!=DOWNLOAD || n!=7 || get16(p+5)>=size){error("Invalid file offset");return;}
        uint16_t offset=get16(p+5);put16(out+6,offset);out[5]=DOWNLOAD;
        const size_t count=std::min<unsigned>(size-offset,maxPayload-8);memcpy(out+8,file.get()+offset,count);
        reply.notify(out,count+8,client);vebus::erase_secret(out,sizeof out);return;
    }
    if(p[0]==PUT){
        if(phase!=RECEIVING || n<8 || get16(p+5)!=used || n-7>unsigned(size-used)){error("Unexpected file offset");return;}
        memcpy(file.get()+used,p+7,n-7);used+=n-7;
    }
    if(p[0]==STAGE && phase==RECEIVING){
        if(used!=size || esp_rom_crc32_le(0,file.get(),size)!=checksum){fail("Incomplete file or checksum mismatch");}
        else {
            char why[100]{};
            if(listener_upload_load(file.get(),size,"installer.rvsc",why,sizeof why)){phase=STAGED;releaseBytes();refresh();}
            else fail(why);
        }
    }
    if(p[0]==APPLY && phase==STAGED){
        refresh();
        if(!checked || !compatible){error("File comparison incomplete or refused");return;}
        char why[100]{};
        if(listener_upload_start(why,sizeof why,false)){phase=APPLYING;security_log::add(security_log::Event::SETTINGS_FILE);}else fail(why);
    }
    if(p[0]==CLOSE && !applying()){reset();}
    if(phase==FAILED || (phase==STAGED && checked && !compatible)){error(message,254);return;}
    out[5]=phase;put16(out+6,size);put32(out+8,checksum);put16(out+12,used);put16(out+14,changes);
    out[16]=flags|(checked?8:0)|(compatible?16:0);reply.notify(out,17,client);
}
}
#endif
