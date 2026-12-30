#include "smartsolar_mqtt.h"
#include "smartsolar.h"
#include "ha_mqtt.h"
#include <cstdio>

namespace smartsolar {
namespace {
struct Metric { const char *key,*label,*unit,*device_class; };
const Metric metrics[]={
    {"power","PV power","W","power"},
    {"yield_today","Yield today","kWh","energy"},
    {"voltage","Battery voltage","V","voltage"},
    {"current","Charge current","A","current"},
    {"load_current","Load current","A","current"},
    {"stage","Charge stage","",""},
    {"error","Charger error code","",""},
    {"rssi","Signal strength","dBm","signal_strength"}
};
constexpr int WIDTH=sizeof metrics/sizeof metrics[0];
} // namespace
int entity_count() { return SLOTS*WIDTH+2; }

bool discovery(int index, unsigned mask, const ha::Settings &cfg, const ha::Ids &ids,
               char *topic, size_t tcap, char *payload, size_t cap) {
    if (index<0 || index>=entity_count() || !topic || !tcap || !payload || !cap) return false;
    *payload=0;
    const unsigned slot=index/WIDTH;
    const bool total=slot==SLOTS;
    const int field=index%WIDTH;
    const Metric &m=metrics[field];
    char group[16], path[40], label[32];
    if (total) {
        snprintf(group,sizeof group,"solar");
        snprintf(path,sizeof path,"%s",m.key);
        snprintf(label,sizeof label,"SmartSolar combined");
    } else {
        snprintf(group,sizeof group,"mppt%u",slot+1);
        snprintf(path,sizeof path,"%s.%s",group,m.key);
        snprintf(label,sizeof label,"SmartSolar MPPT %u",slot+1);
    }
    const int n=snprintf(topic,tcap,"%s/sensor/%s/%s_%s/config",cfg.prefix,ids.node,group,m.key);
    if (n<0 || size_t(n)>=tcap) return false;
    if (!cfg.discovery || !(total?mask:(mask & (1u<<slot)))) return true; // retained deletion
    // A combined daily sum can fall in steps as controllers reset at different
    // times. Only individual yields are suitable for accumulating HA statistics.
    const char *stats=field==1 ? (total?"":"\"state_class\":\"total_increasing\",") :
                      *m.unit ? "\"state_class\":\"measurement\"," : "";
    char units[100]={};
    if (*m.unit) snprintf(units,sizeof units,"\"unit_of_measurement\":\"%s\",\"device_class\":\"%s\",",m.unit,m.device_class);
    const int len=snprintf(payload,cap,
        "{\"name\":\"%s\",\"unique_id\":\"%s_%s_%s\",%s%s%s"
        "\"state_topic\":\"%s/solar\",\"value_template\":\"{{ value_json.%s | default(none) }}\","
        "\"expire_after\":35,\"availability_mode\":\"all\",\"availability\":[{\"topic\":\"%s/status\"},"
        "{\"topic\":\"%s/solar\",\"value_template\":\"{{ 'online' if value_json.%s | default(none) is not none else 'offline' }}\"}],"
        "\"device\":{\"identifiers\":[\"%s_%s\"],\"via_device\":\"%s\",\"name\":\"brain_zero %s\","
        "\"manufacturer\":\"brain_zero\",\"model\":\"SmartSolar BLE monitor\",\"configuration_url\":\"%ssettings/solar\"}}",
        m.label,ids.node,group,m.key,units,stats,field>=6?"\"entity_category\":\"diagnostic\",":"",
        cfg.base,path,cfg.base,cfg.base,path,ids.node,group,ids.node,label,ids.url);
    if (len<0 || size_t(len)>=cap) { *payload=0; return false; }
    return true;
}
} // namespace smartsolar
