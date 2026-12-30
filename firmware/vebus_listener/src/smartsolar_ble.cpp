#ifdef BRAIN_ZERO_BLE
#include "smartsolar.h"
#include "smartsolar_ble.h"
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <Preferences.h>
#include "installer_ble.h"
#include "esp_timer.h"
#include "mbedtls/aes.h"
#include "mbedtls/platform_util.h"
#include "nimble/nimble/host/include/host/ble_gap.h"
#include "nimble/nimble/host/include/host/ble_hs.h"

namespace smartsolar {
namespace {
constexpr char STORE_KEY[] = "solar-v1";
Config config;
Monitor monitor;
bool scanning=false;
uint32_t last_tick=0, last_attempt=0;

// The host never handles a key or writes flash. One mailbox per configured
// address bounds work even if many unrelated advertisements are nearby.
struct Mailbox {
    Packet packet;
    bool pending;
};
Mailbox mailbox[SLOTS] = {};
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
// Session diagnostics, without retaining other radios' addresses or data.
struct ScanCounts { uint32_t reports, solar, matched; };
ScanCounts counts{};
int gap_event(ble_gap_event *event, void *) {
    if (event->type!=BLE_GAP_EVENT_DISC) return 0;
    const auto &ad=event->disc;
    Packet packet{};
    const bool solar=extract(ad.data,ad.length_data,packet);
    uint8_t address[6];
    for (unsigned i=0;i<6;++i) address[i]=ad.addr.val[5-i];
    packet.rssi=ad.rssi;
    packet.received_us=esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    ++counts.reports;
    if (solar) ++counts.solar;
    for (unsigned i=0;i<SLOTS;++i) {
        const Binding &b=config.slot[i];
        if (b.enabled() && !memcmp(address,b.address,6)) {
            ++counts.matched;
            if (!solar) break;
            mailbox[i].packet=packet;
            mailbox[i].pending=true;
            break;
        }
    }
    portEXIT_CRITICAL(&lock);
    return 0;
}

bool decrypt(const uint8_t *key, const uint8_t *iv, const uint8_t *in, uint8_t *out) {
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    uint8_t nonce[16], stream[16]={};
    memcpy(nonce,iv,16);
    size_t offset=0;
    bool ok=mbedtls_aes_setkey_enc(&aes,key,128)==0 &&
        mbedtls_aes_crypt_ctr(&aes,12,&offset,nonce,stream,in,out)==0;
    mbedtls_aes_free(&aes);
    mbedtls_platform_zeroize(stream,sizeof stream);
    return ok;
}
} // namespace

void begin(Preferences &store) {
    config=Config{};
    const size_t size=store.isKey(STORE_KEY)?store.getBytesLength(STORE_KEY):0;
    if ((size!=sizeof config && size!=offsetof(Config,scheduled)) ||
        store.getBytes(STORE_KEY,&config,size)!=size || !config.valid())
        config=Config{};
}
bool set_scheduled(Preferences &store,bool on) {
    if (on && !config.mask()) return false;
    Config next=config;
    next.scheduled=on;
    const bool saved=store.putBytes(STORE_KEY,&next,sizeof next)==sizeof next;
    mbedtls_platform_zeroize(&next,sizeof next);
    if (saved) config.scheduled=on;
    return saved;
}
Summary summary() {
    auto s=monitor.summary(config.mask(),esp_timer_get_time(),scanning);
    s.scheduled=config.scheduled;
    return s;
}
const char *configure(Preferences &store, unsigned slot, bool remove,
                      const char *address, const char *key) {
    if (slot>=SLOTS) return "Invalid charger slot.";
    Config next=config;
    const char *error=nullptr;
    next.scheduled=0; // a different set of panels requires fresh owner opt-in
    if (remove) next.slot[slot]=Binding{};
    else if (!parse_binding(address,key,next.slot[slot]))
        error="Use the Bluetooth address and 32 hexadecimal characters from Instant Readout Details.";
    if (!error && !next.valid()) error="Each charger can only be added once.";
    if (!error && store.putBytes(STORE_KEY,&next,sizeof next)!=sizeof next)
        error="Unable to save charger settings.";
    if (!error) {
        portENTER_CRITICAL(&lock);
        config.slot[slot]=next.slot[slot];
        config.scheduled=0;
        mailbox[slot].pending=false;
        portEXIT_CRITICAL(&lock);
        monitor.slot[slot]=Reading{};
    }
    mbedtls_platform_zeroize(&next,sizeof next);
    return error;
}

unsigned enabled_mask() { return config.mask(); }
size_t state_json(char *out, size_t cap, bool console) {
    size_t n=monitor.json(config.mask(),esp_timer_get_time(),scanning,out,cap);
    if (!console || !n) return n;
    // Only the session-authenticated local settings page gets address suffixes.
    --n;
    portENTER_CRITICAL(&lock);
    const auto seen=counts;
    portEXIT_CRITICAL(&lock);
    const int extra=snprintf(out+n,cap-n,",\"reports\":%lu,\"solar_reports\":%lu,\"address_reports\":%lu",
                             (unsigned long)seen.reports,(unsigned long)seen.solar,(unsigned long)seen.matched);
    if (extra<0 || size_t(extra)>=cap-n) return 0;
    n+=extra;
    for (unsigned i=0;i<SLOTS;++i) {
        const auto &b=config.slot[i];
        const int k=snprintf(out+n,cap-n,"%s\"%02X:%02X\"%s", i?",":",\"ends\":[",
                             b.address[4],b.address[5],i+1==SLOTS?"]}":"");
        if (k<0 || size_t(k)>=cap-n) return 0;
        n+=k;
    }
    return n;
}

void poll(bool paused) {
    if (!scanning && !config.mask()) return;
    const uint32_t now=millis();
    if (!paused && now-last_tick<100) return;
    last_tick=now;
    if (!installer_ble::allocated() || !ble_hs_synced()) { scanning=false; return; }
    // The battery clients pre-empt discovery during connection attempts.
    // No advertising, GATT client, results list or extra task for the MPPTs.
    if (scanning && !ble_gap_disc_active()) scanning=false;
    if (paused || !config.mask()) {
        if (scanning) {
            ble_gap_disc_cancel();
            scanning=ble_gap_disc_active();
        }
        return;
    }
    if (!scanning && now-last_attempt>=1500 && !ble_gap_conn_active() && !ble_gap_disc_active()) {
        last_attempt=now;
        ble_gap_disc_params p{};
        p.passive=1;
        p.itvl=480; // 300 ms, in units of 0.625 ms
        p.window=96; // 60 ms, shared with Wi-Fi, batteries and installer
        p.filter_duplicates=0;
        scanning=ble_gap_disc(BLE_OWN_ADDR_PUBLIC,BLE_HS_FOREVER,&p,gap_event,nullptr)==0;
    }
    for (unsigned i=0;i<SLOTS;++i) {
        Packet packet;
        portENTER_CRITICAL(&lock);
        const bool pending=mailbox[i].pending;
        if (pending) { packet=mailbox[i].packet; mailbox[i].pending=false; }
        portEXIT_CRITICAL(&lock);
        if (pending) monitor.accept(i,decode(config.slot[i],packet,decrypt));
    }
}
} // namespace smartsolar
#endif
