#include "ess_policy.h"
#include "charger_settings.h"
#include "inverter_controls.h"
#include "ha_mqtt.h"
#include <cstring>
#include <initializer_list>
#include <cassert>
#include <cstdio>

int main() {
    using multiplus_ii::find;
    unsigned models = 0;
    for (unsigned prefix = 2600; prefix < 2700; ++prefix) {
        const auto *m = find(prefix * 1000 + 563);
        if (!m) continue;
        ++models;
        auto l = ess::model_limits(m, 1000);
        assert(l.min_cv < 100*m->nominal_voltage && l.max_cv > 100*m->nominal_voltage);
        assert(l.input_da == m->transfer_a * 10 && l.discharge_w <= ess::HARD_MAX_W);
        assert(l.voltage_ok(l.min_cv) && l.voltage_ok(l.max_cv));
        assert(!l.voltage_ok(l.min_cv-1) && !l.voltage_ok(l.max_cv+1));
        assert(m->charger_a ? l.charge_w > 0 : l.charge_w == -1);
    }
    assert(models == 24);
    const auto a=ess::model_limits(find(2623563),500,2623563), b=ess::model_limits(find(2628459),500,2628459);
    const auto c=ess::model_limits(find(2611552),160), d=ess::model_limits(find(2605556),320);
    const auto missing=ess::model_limits(nullptr,500);
    assert(a.continuous_w==4000 && a.discharge_w==5000 && b.discharge_w==2400 && c.discharge_w==2400);
    assert(ess::model_limits(find(2623556),500,2623556).discharge_w==4000);
    assert(a.input_da==500 && b.input_da==320 && c.input_da==160 && d.input_da==320);
    assert(a.charge_at_cv(*find(2623563),5300)==3500 && b.charge_at_cv(*find(2628459),5300)==1855);
    assert(!c.voltage_ok(4900) && !d.voltage_ok(4900) && !a.voltage_ok(1250));
    assert(!missing.voltage_ok(4900) && missing.voltage_ok(0) && missing.discharge_w<0);
    ess::Settings old, edit;
    old.max_discharge_w=edit.max_discharge_w=5000;
    edit.min_soc=30;
    assert(ess::limits_allow_edit(old,edit,b)); // correct an unrelated setting after swapping units
    edit.max_discharge_w=2401; assert(!ess::limits_allow_edit(old,edit,b));
    edit.max_discharge_w=2400; assert(ess::limits_allow_edit(old,edit,b));
    edit.voltage_hold_cv=4900; assert(!ess::limits_allow_edit(old,edit,c));
#ifdef BRAIN_ZERO_BLE
    edit.voltage_hold_cv=2400; edit.voltage_release_cv=5300;
    assert(!ess::thresholds_match(edit,c));
#endif
    ess::Settings external;
    external.enabled=true; external.mode=ess::Mode::EXTERNAL_CONTROL;
    ess::Inputs in; in.power_valid=true; in.acout_w=1000;
    in.model_charge_w=1855; in.model_discharge_w=2400;
    ess::Policy policy;
    external.grid_setpoint_w=-5000;
    auto decision=policy.decide(external,in,5000);
    assert(decision.target_w==1400 && decision.setpoint_w==1400);
    external.grid_setpoint_w=5000;
    decision=policy.decide(external,in,-5000);
    assert(decision.target_w==-2855 && decision.setpoint_w==-2855);
    vebus::State st;
    st.last_multi=st.led_t=st.inverter_firmware_at=st.limit_min_a.t=st.limit_max_a.t=st.limit_a.t=100;
    st.inverter_firmware=2628459; st.ac_input_config=4; st.limit_max_a.v=50; st.limit_min_a.v=4; st.limit_a.v=10;
    auto v=inverter::view(st,{},true,100);
    assert(v.maximum==32 && v.current_adjustable);
    inverter::Command cmd; char why[160];
    assert(inverter::parse("ac_input_limit","32.1",cmd,why,sizeof why));
    assert(!inverter::validate(cmd,v,why,sizeof why));
    st.inverter_firmware=0; assert(!inverter::view(st,{},true,100).current_adjustable);
    charger::Parameter voltage;
    voltage.info=true; voltage.known=true; voltage.scale=-100;
    voltage.minimum=4800; voltage.maximum=6400;
    assert(!charger::schema_ok(charger::ABSORPTION,voltage,charger::Profile::CHARGER,12,2609510));
    voltage.minimum=1200; voltage.maximum=1600;
    assert(charger::schema_ok(charger::ABSORPTION,voltage,charger::Profile::CHARGER,12,2609510));
    assert(!charger::schema_ok(charger::ABSORPTION,voltage,charger::Profile::CHARGER,12,9999999));
    ha::Ids ids; ha::Settings mqtt;
    char topic[160], payload[1024];
    unsigned matched=0;
    for (int i=0;i<ha::entity_count();++i) {
        ids.limits=b;
        assert(ha::discovery(i,mqtt,ids,false,topic,sizeof topic,payload,sizeof payload));
        if (!strstr(topic,"/max_discharge/config")) continue;
        assert(strstr(payload,"\"max\":2400"));
        ids.limits=a;
        assert(ha::discovery(i,mqtt,ids,false,topic,sizeof topic,payload,sizeof payload));
        assert(strstr(payload,"\"max\":5000"));
        ids.limits=missing;
        assert(ha::discovery(i,mqtt,ids,false,topic,sizeof topic,payload,sizeof payload));
        assert(!payload[0]);
        ++matched;
    }
    assert(matched==1);
    web::EssView heat_view{};
    ha::Extra extra{};
    char state_json[4096];
    for(auto phase : {ess::LowHeat::NORMAL,ess::LowHeat::WAIT_CLEAR,ess::LowHeat::RETRY,ess::LowHeat::LOCKED}) {
        heat_view.low_heat=phase;
        assert(ha::state_json(st,heat_view,100,extra,state_json,sizeof state_json));
        assert(strstr(state_json,phase==ess::LowHeat::LOCKED ?
            "\"low_load_overheating\":\"ON\"" : "\"low_load_overheating\":\"OFF\""));
    }
    puts("24 model profiles, model swaps, fresh AC ranges and unknown identity passed");
}
