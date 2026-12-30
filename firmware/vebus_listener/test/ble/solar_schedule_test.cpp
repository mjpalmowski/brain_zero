// Host only. Feed the real scheduler and monitor. No test routes in controller firmware.
#include "ess_policy.h"
#include "smartsolar.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace ess;

static void readings() {
    smartsolar::Monitor m;
    smartsolar::Reading r;
    r.result=smartsolar::Result::GOOD;
    r.voltage_cv=5200; r.current_da=25; r.watts=140; r.state=3;
    r.error=0; r.yield_ckwh=24; r.received_us=1000000; r.counter=65535;
    for (int i=0;i<4;++i) m.accept(i,r);
    assert(m.summary(15,1000001,true).dc_w<0);
    r.counter=0; r.received_us+=1000000;
    for (int i=0;i<4;++i) m.accept(i,r);
    auto s=m.summary(15,2000001,true);
    assert(s.watts==560 && s.yield_ckwh==96 && s.online==4 && s.faults==0);
    assert(s.available(2000001,52)==520 && s.available(2000001,26)<0);
    assert(s.available(7000000,52)<0 && s.available(1500000,52)<0);
    assert(m.summary(15,2000001,false).dc_w<0);
    ++r.counter; r.received_us=3000000; r.error=17;
    m.accept(2,r);
    s=m.summary(15,3000001,true);
    assert(s.faults==1 && s.dc_w<0 && s.online==4);
    r.error=0;
    for (int t=4;t<=5;++t) {
        ++r.counter;r.received_us=t*1000000;
        m.accept(2,r);
        assert((m.summary(15,r.received_us,true).dc_w>=0)==(t==5));
    }
    assert(m.summary(15,7000000,true).dc_w<0);
    assert(m.summary(15,7000000,true).watts==560);
    assert(m.summary(15,32000000,true).watts<0);
}

int main() {
    readings();
    Settings s;
    s.enabled=true; s.min_soc=20; s.grid_setpoint_w=0; s.max_charge_w=1000;
    s.max_feed_in_w=0; s.grid_ct=true;
    Schedule &w=s.schedule[0];w.enabled=true;w.start_s=9*3600;w.duration_s=7200;w.soc=80;
    Inputs in;
    in.clock_valid=true;in.local.tm_hour=10;in.local.tm_mday=12;in.local.tm_wday=2;in.local.tm_yday=173;
    in.soc_valid=true;in.soc_settled=true;in.soc=80;in.power_valid=true;in.acout_w=600;in.bat_v=52;
    in.now=in.voltage_at=1000000;in.ac_budget_w=5000;in.charging_import_w=5000;
    for(int bounded=0;bounded<2;bounded++) {
        s.converter_cap=bounded;
        in.solar_schedule=false;in.solar_w=-1;
        auto step=[&](int load=600,int last=0){ Policy p;return p.decide(s,in,last,load); };
        auto baseline=step();
        assert(baseline.target_w==-599);
        in.solar_w=520;
        const auto monitor=step();
        assert(baseline.setpoint_w==monitor.setpoint_w && baseline.target_w==monitor.target_w &&
               monitor.solar_hold_w<0 && baseline.flags==monitor.flags);
        in.solar_schedule=true;
        auto d=step();
        assert(d.solar_hold_w==416 && d.target_w==-184 && d.shadow_surplus_w==0);
        assert(d.flags&FLAG_NO_DC_PV_FEED_IN);
        in.soc=81;
        assert(step().solar_hold_w==494);
        in.soc=80.5;
        assert(step().solar_hold_w==455);
        in.soc=100;w.soc=100;
        assert(step().solar_hold_w<0);
        w.soc=80;
        in.soc=80; in.solar_w=1500;
        assert(step().target_w==0 && step().shadow_surplus_w==900);
        assert(step().flags==baseline.flags);
        in.solar_w=0;
        assert(step(3000).setpoint_w==-2999);
        in.solar_w=-1;
        assert(step(3000).setpoint_w==-2999 && step().shadow_surplus_w<0);
        in.solar_w=1500;
        assert(step(-300).solar_hold_w<0);
        s.max_discharge_w=50;
        assert(step().target_w==-550);
        s.max_discharge_w=0;
        assert(step().flags&FLAG_NO_FEED_IN);
        s.max_discharge_w=-1;
        in.charge_guard_w=0;
        assert(step().solar_hold_w<0 && (step().flags&FLAG_NO_CHARGE));
        in.charge_guard_w=-1;
        in.soc_settled=false;assert(step().solar_hold_w<0);
        in.soc_settled=true;
        s.grid_after_target(0,true);
        assert(step().grid_hold && step().solar_hold_w<0 && step().target_w==-600);
        s.grid_after_target(0,false);
        in.soc=65;in.solar_w=520;
        d=step();
        assert(d.charging && d.shadow_charge_w==480 && d.solar_hold_w<0);
        in.solar_w=-1;
        assert(step().target_w==d.target_w && step().flags==d.flags && step().setpoint_w==d.setpoint_w);
        in.soc=80;in.solar_w=1500;w.enabled=false;
        assert(step().target_w==0 && step().solar_hold_w<0 && step().shadow_charge_w<0);
        w.enabled=true;
    }
    puts("PASS four inputs, freshness, low/high solar, holds, hard limits and shadow-only proposals");
}
