#ifdef BRAIN_ZERO_INSTALLER
#include "installer_models.h"
#include "installer_delta.h"
#include "installer_files.h"
#include "web.h"
#include "settings_access.h"
#include <NimBLEDevice.h>
#include <cJSON.h>
#include <esp_rom_crc.h>
#include <cmath>
#include <memory>

namespace installer_models {
namespace {
struct Buffer {
    std::unique_ptr<uint8_t[]> data;
    size_t size=0;
    bool allocate(size_t n) {
        size=n;data.reset(n?new(std::nothrow) uint8_t[n]:nullptr);
        return !n || bool(data);
    }
    ~Buffer(){if(data)vebus::erase_secret(data.get(),size);}
};
// Convert each trusted controller model to CBOR without constructing a JSON tree.
// A model is bounded by the existing firmware serializer. Strings with escapes
// are decoded one at a time and maps/arrays use indefinite lengths (RFC 8949).
struct Encoder {
    uint8_t *out;
    size_t n,cap;
    void byte(uint8_t v){if(n<cap && out)out[n]=v;++n;}
    void head(uint8_t major,uint64_t value) {
        if(value<24){byte(major|value);return;}
        unsigned count=value<=255?1:value<=65535?2:value<=UINT32_MAX?4:8;
        byte(major|(count==1?24:count==2?25:count==4?26:27));
        for(unsigned i=count;i;--i)byte(value>>((i-1)*8));
    }
    void string(const char *s,size_t length){head(0x60,length);for(size_t i=0;i<length;++i)byte(s[i]);}
    bool encode(const char *p) {
        while(*p && n<=cap) {
            switch(*p) {
            case ' ':case '\n':case '\r':case '\t':case ':':case ',':++p;break;
            case '{':byte(0xbf);++p;break;
            case '[':byte(0x9f);++p;break;
            case ']':case '}':byte(0xff);++p;break;
            case 'n':if(strncmp(p,"null",4))return false;byte(0xf6);p+=4;break;
            case 't':if(strncmp(p,"true",4))return false;byte(0xf5);p+=4;break;
            case 'f':if(strncmp(p,"false",5))return false;byte(0xf4);p+=5;break;
            case '"':{
                const char *start=++p;bool escaped=false;
                while(*p && *p!='"'){if(*p=='\\'){escaped=true;if(!*++p)return false;}++p;}
                if(!*p)return false;
                if(escaped){
                    std::unique_ptr<cJSON,decltype(&cJSON_Delete)> value(cJSON_ParseWithLength(start-1,p-start+2),cJSON_Delete);
                    if(!value || !cJSON_IsString(value.get()))return false;
                    string(value->valuestring,strlen(value->valuestring));
                }else string(start,p-start);
                ++p;break;
            }
            default:{
                if(*p!='-' && (*p<'0' || *p>'9'))return false;
                char *end=nullptr;double value=strtod(p,&end);
                if(p==end || !std::isfinite(value))return false;
                p=end;
                if(value>=-9007199254740991. && value<=9007199254740991. && trunc(value)==value)
                    head(value<0?0x20:0,uint64_t(value<0?-1-value:value));
                else {uint64_t raw;memcpy(&raw,&value,8);byte(0xfb);for(int i=7;i>=0;--i)byte(raw>>(i*8));}
            }}
        }
        return n<=cap;
    }
};
struct Exchange {
    uint32_t id=0,crc=0;
    uint8_t model=0;
    bool edit=false,applied=false,delta=false;
    uint16_t used=0;
    int status=0;
    Buffer patch,snapshot;
};
std::unique_ptr<Exchange> active;
struct CachedModel { uint8_t group=0;uint32_t crc=0,seen=0;Buffer bytes; };
struct Cache { CachedModel entries[3];uint16_t index[512]; };
std::unique_ptr<Cache> cache;
uint32_t fullBytes=0,wireBytes=0;
void reduce(Exchange &e) {
    if(e.edit || e.status!=200 || e.used || e.snapshot.size<16 || e.snapshot.size>4096)return;
    switch(e.model){
        case 1:case 2:case 3:case 4:case 7:case 10:case 12:case 14:case 24:break;
        default:return; // Never retain credentials, admin replies or firmware nonces.
    }
    if(!cache)cache.reset(new(std::nothrow) Cache);
    if(!cache)return;
    auto *entry=&cache->entries[0];const uint32_t now=millis();
    for(auto &c:cache->entries){
        if(c.group==e.model){entry=&c;break;}
        if(!c.group || (entry->group && now-c.seen>now-entry->seen))entry=&c;
    }
    const size_t length=e.snapshot.size;
    const uint32_t crc=esp_rom_crc32_le(0,e.snapshot.data.get(),length);
    fullBytes+=length;
    if(e.crc && entry->group==e.model && entry->crc==e.crc){
        if(entry->bytes.size==length && !memcmp(entry->bytes.data.get(),e.snapshot.data.get(),length)){
            e.delta=true;e.snapshot.allocate(0);entry->seen=now;return;
        }
        Buffer packed;
        if(packed.allocate(length)){
            auto *bytes=packed.data.get();
            size_t n=installer_delta::pack(entry->bytes.data.get(),entry->bytes.size,e.snapshot.data.get(),
                length,bytes+6,length-6,cache->index);
            if(n && n+6<length){
                bytes[0]=length;bytes[1]=length>>8;
                for(unsigned i=0;i<4;++i)bytes[2+i]=crc>>(i*8);
                const size_t oldLength=entry->bytes.size;
                entry->bytes.data.swap(e.snapshot.data);entry->bytes.size=length;
                e.snapshot.data.swap(packed.data);e.snapshot.size=n+6;
                // packed now owns the old entry, which may have a different length.
                packed.size=oldLength;
                e.delta=true;entry->crc=crc;entry->seen=now;wireBytes+=e.snapshot.size;return;
            }
        }
    }
    if(entry->bytes.allocate(length)){
        memcpy(entry->bytes.data.get(),e.snapshot.data.get(),length);
        entry->group=e.model;entry->crc=crc;entry->seen=now;
    }else entry->group=0;
    wireBytes+=length;
}

uint16_t u16(const uint8_t *p){return p[0]|(uint16_t(p[1])<<8);}
uint32_t u32(const uint8_t *p){return u16(p)|(uint32_t(u16(p+2))<<16);}
void put(uint8_t *p,unsigned v){p[0]=v;p[1]=v>>8;}
bool build(Exchange &e) {
    std::unique_ptr<cJSON,decltype(&cJSON_Delete)> fields(cJSON_CreateObject(),cJSON_Delete);
    if(!fields)return false;
    if(e.model==1 && !e.edit && !cJSON_AddStringToObject(fields.get(),"view","overview"))return false;
    for(unsigned i=0;i<e.used;){
        if(i+2>e.used)return false;
        char key[40];uint8_t id=e.patch.data[i++],length=e.patch.data[i++];
        if(!web::installer_field(e.model,id,key,sizeof key) || i+length>e.used ||
           cJSON_HasObjectItem(fields.get(),key) || memchr(&e.patch.data[i],0,length))return false;
        char value[256];
        memcpy(value,&e.patch.data[i],length);value[length]=0;i+=length;
        const bool ok=cJSON_AddStringToObject(fields.get(),key,value)!=nullptr;
        vebus::erase_secret(value,sizeof value);
        if(!ok)return false;
    }
    const char *model=web::installer_model(e.model,e.edit,fields.get(),e.status);
    for(auto *field=fields->child;field;field=field->next)
        if(field->valuestring)vebus::erase_secret(field->valuestring,strlen(field->valuestring));
    Encoder measure{nullptr,0,16384};
    if(!measure.encode(model) || !e.snapshot.allocate(measure.n))return false;
    Encoder encoder{e.snapshot.data.get(),0,measure.n};
    return encoder.encode(model) && encoder.n==measure.n;
}
}
void reset(){active.reset();cache.reset();}
void counters(uint32_t &full,uint32_t &wire){full=fullBytes;wire=wireBytes;}
void command(const uint8_t *p,unsigned n,uint16_t client,unsigned mtu,uint32_t boot,NimBLECharacteristic &out){
    if(n<5 || mtu<23)return;
    const auto id=u32(p+1);const auto op=p[0];
    uint8_t response[installer_files::PACKET]={op};memcpy(response+1,p+1,4);
    auto report=[&](uint8_t code){response[5]=code;out.notify(response,6,client);};
    if(op==SELECT){
        if(n!=17 || !id || u32(p+5)!=boot || p[10]>1 || u16(p+11)>2048 || (!p[10] && u16(p+11) && p[9]!=43)){report(1);return;}
        if(!active || active->id!=id){
            active.reset(new(std::nothrow) Exchange);
            if(!active || !active->patch.allocate(u16(p+11))){reset();report(2);return;}
            active->id=id;active->model=p[9];active->edit=p[10];active->crc=u32(p+13);
        }
    }
    if(!active || active->id!=id){report(3);return;}
    auto &e=*active;
    if(op==PATCH){
        if(e.applied || n<8 || u16(p+5)!=e.used || e.used+n-7>e.patch.size){report(1);return;}
        memcpy(e.patch.data.get()+e.used,p+7,n-7);e.used+=n-7;
    }
    if(op==COMMIT && !e.applied){
        if(n!=5 || e.used!=e.patch.size || (e.used && e.crc!=esp_rom_crc32_le(0,e.patch.data.get(),e.used))){report(1);return;}
        e.applied=true;
        if(!build(e)){e.status=0;}else reduce(e);
        if(e.patch.data)vebus::erase_secret(e.patch.data.get(),e.patch.size);
    }
    if((op==COMMIT || op==FETCH) && !e.status){report(4);return;}
    if(op==FETCH){
        if(n!=7 || u16(p+5)>=e.snapshot.size){report(1);return;}
        unsigned offset=u16(p+5);
        size_t count=std::min<unsigned>(std::min<unsigned>(mtu-3,sizeof response)-8,e.snapshot.size-offset);
        put(response+6,offset);memcpy(response+8,e.snapshot.data.get()+offset,count);
        out.notify(response,count+8,client);vebus::erase_secret(response,sizeof response);return;
    }
    put(response+6,e.used);put(response+8,e.snapshot.size|(e.delta?0x8000:0));put(response+10,e.status);
    out.notify(response,12,client);
}
}
#endif
