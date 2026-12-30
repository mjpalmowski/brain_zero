#include "smartsolar.h"
#include <cstdio>
#include <cstring>

namespace smartsolar {
namespace {
bool uniform(const uint8_t *p, size_t n, uint8_t b) {
    for (size_t i=0; i<n; ++i) if (p[i]!=b) return false;
    return true;
}
int hex(char c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}
bool bytes(const char *s, uint8_t *out, unsigned n, bool colon) {
    if (!s || strlen(s) != (colon ? 3*n-1 : 2*n)) return false;
    for (unsigned i=0;i<n;++i) {
        if (colon && i && *s++!=':') return false;
        int hi=hex(*s++), lo=hex(*s++);
        if (hi<0 || lo<0) return false;
        out[i]=uint8_t(hi*16+lo);
    }
    return true;
}
uint16_t le(const uint8_t *p) { return p[0] | (uint16_t(p[1])<<8); }
struct Json {
    char *p;
    size_t remaining;
    template<typename... Args> void add(const char *format, Args... args) {
        if (!remaining) return;
        const int n=snprintf(p,remaining,format,args...);
        if (n<0 || size_t(n)>=remaining) { remaining=0; return; }
        p+=n;
        remaining-=n;
    }
    void number(const char *key, bool known, int value, unsigned scale=1) {
        add(",\"%s\":",key);
        if (!known) add("null");
        else if (scale==1) add("%d",value);
        else add("%.*f",scale==10?1:2,double(value)/scale);
    }
};
} // namespace

bool Binding::enabled() const { return !uniform(address,6,0); }
unsigned Config::mask() const {
    unsigned bits=0;
    for (unsigned i=0;i<SLOTS;++i) if (slot[i].enabled()) bits|=1u<<i;
    return bits;
}
bool Config::valid() const {
    if (version!=1 || scheduled>1 || (scheduled && !mask())) return false;
    for (unsigned i=0;i<SLOTS;++i) {
        const auto &b=slot[i];
        if (!b.enabled()) {
            if (!uniform(b.key,16,0)) return false;
            continue;
        }
        if (uniform(b.address,6,255) || uniform(b.key,16,0)) return false;
        for (unsigned j=0;j<i;++j)
            if (!memcmp(b.address,slot[j].address,6)) return false;
    }
    return true;
}
bool parse_binding(const char *address, const char *key, Binding &out) {
    Binding b;
    if (!bytes(address,b.address,6,true) || !b.enabled() || uniform(b.address,6,255) ||
        !bytes(key,b.key,16,false) || uniform(b.key,16,0)) return false;
    out=b;
    return true;
}

// BLE advertising data is a list of length-prefixed fields. Never inspect
// bytes outside the manufacturer field or combine two different records.
bool extract(const uint8_t *ad, size_t n, Packet &packet) {
    if (!ad || n>31) return false;
    const uint8_t *found=nullptr;
    while (n) {
        const unsigned len=*ad++;
        --n;
        if (!len || len>n) return false;
        if (ad[0]==0xff) {
            if (found || len<23 || len>27 || le(ad+1)!=0x02e1 ||
                ad[3]!=0x10 || ad[7]!=0x01) return false;
            found=ad+3;
        }
        n-=len; ad+=len;
    }
    if (!found) return false;
    memcpy(packet.bytes,found,sizeof packet.bytes);
    return true;
}

const char *stage(uint8_t code) {
    switch (code) {
    case 0: return "Off";
    case 2: return "Fault";
    case 3: return "Bulk";
    case 4: return "Absorption";
    case 5: return "Float";
    case 6: return "Storage";
    case 7: return "Equalize";
    case 11: return "Power supply";
    case 245: return "Starting";
    case 247: return "Auto equalize";
    case 252: return "External control";
    default: return nullptr;
    }
}
Reading decode(const Binding &binding, const Packet &packet, Decrypt decrypt) {
    Reading r;
    const uint8_t *b=packet.bytes;
    r.received_us=packet.received_us;
    r.rssi=packet.rssi;
    r.result=Result::INVALID;
    if (!binding.enabled() || b[0]!=0x10 || b[4]!=1 || !decrypt) return r;
    if (b[7]!=binding.key[0]) { r.result=Result::KEY_MISMATCH; return r; }
    // Victron Extra Manufacturer Data, Solar Charger (record 0x01), p.3.
    const uint8_t iv[16]={b[5],b[6]};
    uint8_t data[12];
    if (!decrypt(binding.key,iv,b+8,data)) return r;
    const int16_t v=int16_t(le(data+2)), a=int16_t(le(data+4));
    const uint16_t watts=le(data+8);
    // Instant Readout is unauthenticated. Reject implausible samples even
    // when the short key check matches. Preserve explicit N/A sentinels.
    if ((!stage(data[0]) && data[0]!=255) ||
        (v!=32767 && (v<0 || v>8000)) ||
        (a!=32767 && (a < -1200 || a>1200)) ||
        (watts!=65535 && watts>10000)) return r;
    r.state=data[0]; r.error=data[1];
    r.counter=le(b+5);
    r.voltage_cv=v; r.current_da=a; r.yield_ckwh=le(data+6);
    r.watts=watts; r.load_da=le(data+10)&0x1ff;
    r.result=Result::GOOD;
    return r;
}
bool Reading::fresh(int64_t now) const {
    return result==Result::GOOD && now>=received_us && now-received_us<STALE_US;
}

static int delivered(const Reading &r) {
    // A local load on the MPPT can consume some of the panel output. Bound the
    // battery contribution by both measured charge current and PV power.
    if (r.result!=Result::GOOD || r.error!=0 || r.watts==65535 ||
        r.voltage_cv<=0 || r.voltage_cv>8000 || r.current_da==32767) return -1;
    if (r.state==0 && r.watts==0 && r.current_da<=0) return 0;
    if (r.state!=3 && r.state!=4 && r.state!=5 && r.state!=6 && r.state!=252) return -1;
    const int output=r.voltage_cv*int(r.current_da)/1000;
    return output<0 ? 0 : output<r.watts ? output : r.watts;
}

void Monitor::accept(unsigned i, const Reading &sample) {
    Reading &prev=slot[i];
    Reading next=sample;
    if (prev.result==Result::GOOD && next.result==Result::GOOD) {
        const uint16_t delta=uint16_t(next.counter-prev.counter);
        if (!delta) return; // repeated advertisements cannot keep old power alive
        next.advancing=delta<32768 && next.received_us>prev.received_us &&
            next.received_us-prev.received_us<CONTROL_US && delivered(prev)>=0;
    }
    prev=next;
}

Summary Monitor::summary(unsigned mask,int64_t now,bool scanning) const {
    Summary s;
    s.oldest_us=now;
    int pv=0, energy=0, dc=0;
    bool power_ok=mask!=0, energy_ok=mask!=0, safe=mask && scanning;
    for (unsigned i=0;i<SLOTS;++i) if (mask & (1u<<i)) {
        ++s.count;
        const auto &r=slot[i];
        if (!r.fresh(now)) { power_ok=energy_ok=safe=false; continue; }
        ++s.online;
        if (r.error && r.error!=255) ++s.faults;
        if (r.watts==65535) power_ok=false; else pv+=r.watts;
        if (r.yield_ckwh==65535) energy_ok=false; else energy+=r.yield_ckwh;
        const int w=delivered(r);
        if (!r.advancing || w<0 || now-r.received_us>=CONTROL_US) safe=false;
        else dc+=w;
        if (r.received_us<s.oldest_us) s.oldest_us=r.received_us;
        if (r.voltage_cv<s.low_cv) s.low_cv=r.voltage_cv;
        if (r.voltage_cv>s.high_cv) s.high_cv=r.voltage_cv;
    }
    if (power_ok) s.watts=pv;
    if (energy_ok) s.yield_ckwh=energy;
    if (safe) s.dc_w=dc;
    return s;
}

size_t Monitor::json(unsigned mask, int64_t now, bool scanning, char *out, size_t cap) const {
    if (!out || !cap) return 0;
    Json j{out,cap};
    j.add("{\"scanning\":%s",scanning?"true":"false");
    for (unsigned i=0;i<SLOTS;++i) {
        j.add(",\"mppt%u\":{",i+1);
        if (!(mask & (1u<<i))) { j.add("\"configured\":false,\"online\":false}"); continue; }
        const Reading &r=slot[i];
        const bool ok=r.fresh(now);
        const char *status=ok?"online":r.result==Result::WAITING?"waiting":
            now-r.received_us>=STALE_US?"stale":r.result==Result::KEY_MISMATCH?"key_mismatch":"invalid";
        j.add("\"configured\":true,\"online\":%s,\"status\":\"%s\"",ok?"true":"false",status);
        j.number("age_s",r.result!=Result::WAITING,int((now-r.received_us)/1000000));
        j.number("rssi",ok,r.rssi);
        j.number("power",ok && r.watts!=65535,r.watts);
        j.number("yield_today",ok && r.yield_ckwh!=65535,r.yield_ckwh,100);
        j.number("voltage",ok && r.voltage_cv!=32767,r.voltage_cv,100);
        j.number("current",ok && r.current_da!=32767,r.current_da,10);
        j.number("load_current",ok && r.load_da!=511,r.load_da,10);
        j.number("error",ok && r.error!=255,r.error);
        if (ok && stage(r.state)) j.add(",\"stage\":\"%s\"}",stage(r.state));
        else j.add(",\"stage\":null}");
    }
    const auto s=summary(mask,now,scanning);
    j.number("power",s.watts>=0,s.watts);
    j.number("yield_today",s.yield_ckwh>=0,s.yield_ckwh,100);
    j.add("}");
    if (!j.remaining) { *out=0; return 0; }
    return size_t(j.p-out);
}
} // namespace smartsolar
