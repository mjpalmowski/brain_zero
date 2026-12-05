#ifdef BRAIN_ZERO_INSTALLER
#include "installer_image.h"
#include "firmware_ota.h"
#include "firmware_release_job.h"
#include "firmware_maintenance.h"
#include <NimBLEDevice.h>

bool listener_firmware_allowed();
namespace installer_image {
namespace {
uint32_t transfer=0,received=0,touched=0;
bool owns=false,complete=false;
uint32_t read32(const uint8_t *p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
}
void reset(){
    if(owns)firmware_ota::discard("Bluetooth upload interrupted. Choose the application file again.");
    owns=complete=false;transfer=received=touched=0;
}
void expire(){if(transfer && millis()-touched>30000)reset();}
const char *start(uint32_t id,uint32_t size,const char *proof){
    if(!id || !firmware_ota::authorized(proof))return "Reload firmware status.";
    if(owns || firmware_release_job::busy() || !listener_firmware_allowed())return "Finish inverter operations and check mains power.";
    if(const char *error=firmware_ota::start(size))return error;
    transfer=id;received=0;owns=true;complete=false;touched=millis();
    return nullptr;
}
void command(const uint8_t *p,unsigned n,uint16_t client,unsigned mtu,NimBLECharacteristic &out){
    if(n<5 || mtu<23)return;
    const auto id=read32(p+1);const auto op=p[0];const char *error=nullptr;
    if(!id)error="Invalid upload ID";
    else if(id!=transfer)error="Firmware upload expired.";
    else if(op==DATA){
        if(!owns || n<=9 || read32(p+5)!=received)error="Unexpected firmware offset.";
        else if(!(error=firmware_ota::write(p+9,n-9)))received+=n-9;
    }else if(op==FINISH && !complete){
        if(!owns || n!=5)error="Incomplete firmware upload.";
        else if(!(error=firmware_ota::finish())){owns=false;complete=true;}
    }else if(op==CANCEL)reset();
    if(error && owns && id==transfer)reset();
    touched=millis();
    uint8_t reply[128]={op};memcpy(reply+1,p+1,4);reply[5]=error?1:0;
    if(error){
        size_t length=std::min<size_t>(strlen(error),std::min<unsigned>(sizeof reply,mtu-3)-6);
        memcpy(reply+6,error,length);out.notify(reply,6+length,client);
    }else{
        for(unsigned i=0;i<4;++i)reply[6+i]=received>>(i*8);
        out.notify(reply,10,client);
        if(owns)firmware_maintenance::state().activity(touched);
    }
}
}
#endif
