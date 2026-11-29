// Replay synthetic AC power and LED telegram values through the production
// Grid Support limiter and ESS setpoint policy, without opening any device.
#include "grid_support_peak.h"
#include "ess_ac_budget.h"
#include <cassert>
#include <cstdio>

struct Replay {
    ess::GridSupportPeak peak;
    ess::Policy policy;
    ess::Settings cfg;
    vebus::State st;
    int last = 0, cap = 0;
    int solid = 0;
    bool stale_power = false;
    float converter_override = NAN;
    int64_t now = 0;
    ess::Decision command;

    Replay() {
        cfg.enabled = cfg.converter_cap = true;
        cfg.grid_setpoint_w = 0;
        cfg.max_discharge_w = 5000;
        st.inverter_firmware = 2623563;
        st.ac_monitor.phase_count = st.ac_monitor.input_count = st.ac_monitor.last_input = 1;
        auto &p = st.ac_monitor.phases[0];
        p.mains_v = 230;
        p.mains_a_known = true;
        p.device_state = 8;
        st.limit_a.v = st.limit_max_a.v = 50;
    }
    int step(int load, int blink = 0, bool stale_leds = false, bool grid = true) {
        now += 500000;
        auto &p = st.ac_monitor.phases[0];
        p.t = st.ac_monitor.input_t = st.last_multi = st.inverter_firmware_at = now;
        st.acout_w.t = st.acin_w.t = st.inverter_w.t = st.limit_a.t = st.limit_max_a.t = now;
        st.led_t = stale_leds ? -1 : now;
        st.led_on = 1 | solid;
        st.led_blink = blink;
        st.acout_w.v = load;
        st.acin_w.v = -last;
        p.mains_a = fabsf(st.acin_w.v)/p.mains_v;
        st.inverter_w.v = isfinite(converter_override) ? converter_override : st.acin_w.v-load;
        if (stale_power) st.inverter_w.t = -1;
        const auto limits = ess::model_limits(st.electrical_model(now),500,st.inverter_firmware);
        const auto budget = ess::ac_budget(st,now,0,grid);
        cap = peak.ceiling(limits,cfg.max_discharge_w,budget.feeder_w>=0,st,{},now,0,cfg.max_discharge_w);
        auto effective = cfg;
        if (effective.max_discharge_w<0 || effective.max_discharge_w>cap) effective.max_discharge_w=cap;
        ess::Inputs in;
        in.now = now;
        in.soc = 75;
        in.soc_valid = in.power_valid = true;
        in.acout_w = load;
        in.model_charge_w = 3500;
        in.model_discharge_w = cap;
        in.ac_budget_w = budget.feeder_w;
        command = policy.decide(effective,in,last);
        last = command.setpoint_w;
        return load + last;
    }
    void recover() { for(int i=0;i<125;++i) step(1000); }
};

int main() {
    Replay sim;
    assert(sim.step(5500)==4000); // boot under sustained load cannot buy another burst
    sim.recover();
    for(int i=0;i<20;++i) assert(sim.step(5500)==5000 && sim.last==-500);
    for(int i=0;i<300;++i) assert(sim.step(5500)==4000 && sim.last==-1500);
    for(int i=0;i<40;++i) sim.step(1000);
    assert(sim.step(5500)==4000); // 20 s dip is too short
    const int led_warnings[] = {64,96};
    for (int warning : led_warnings) {
        sim.recover();
        assert(sim.step(5500)==5000);
        assert(sim.step(5500,warning)==0 && sim.last==-5500);
        assert(sim.command.flags & ess::FLAG_NO_FEED_IN);
        assert(sim.step(5500,0,true)==0); // lost LED data cannot clear a warning
        sim.step(5500);
        assert(sim.cap==4000);
    }
    sim.recover();
    assert(sim.step(5500)==5000);
    sim.step(5500,0,true);
    assert(sim.cap==4000);
    sim.step(5500,0,false,false);
    assert(sim.cap==4000 && (sim.command.flags & ess::FLAG_NO_FEED_IN));
    sim.step(5500);
    assert(sim.cap==4000);
    sim.recover();
    sim.cfg.max_discharge_w=3200;
    assert(sim.step(5500)==3200);
    sim.cfg.max_discharge_w=-1;
    assert(sim.step(5500)==4000);
    sim.cfg.max_discharge_w=5000;
    sim.recover();
    sim.st.limit_a.v=3;
    sim.step(6000);
    assert(sim.command.flags & ess::FLAG_NO_FEED_IN); // insufficient grid headroom
    sim.st.limit_a.v=50;
    sim.st.inverter_firmware=2623556;
    sim.step(5500);
    assert(sim.cap==4000);
    sim.st.inverter_firmware=2628459;
    sim.step(5500);
    assert(sim.cap==2400);
    Replay steps;
    steps.recover();
    assert(steps.step(5500)==5000);
    for (int remaining=4000; remaining>=0; remaining-=1000) {
        for (int tick=0; tick<4; ++tick) {
            assert(steps.step(5500,32)==remaining);
            assert(steps.last==remaining-5500);
            assert(steps.peak.warning_ceiling()==remaining);
        }
    }
    assert(steps.command.flags & ess::FLAG_NO_FEED_IN);
    Replay clears;
    clears.recover();
    assert(clears.step(3200,32)==2200); // first step uses actual support, even below rating
    for(int i=0;i<119;++i) assert(clears.step(3200)==2200);
    assert(clears.peak.warning_ceiling()==2200);
    for(int i=0;i<4;++i) clears.step(3200);
    assert(clears.peak.warning_ceiling()==-1 && clears.step(3200)==3200);
    clears.recover();
    clears.step(5500);
    assert(clears.step(5500,32)==4000);
    for(int i=0;i<180;++i) assert(clears.step(5500)==4000); // high load prevents re-arming
    assert(clears.step(5500,32)==3000);
    clears.solid=32;
    assert(clears.step(5500)==0 && (clears.command.flags & ess::FLAG_NO_FEED_IN));
    Replay hot;
    hot.recover();
    hot.step(5500);
    assert(hot.step(5500,32)==4000);
    assert(hot.step(5500,32|128)==0); // simultaneous warnings stop support
    Replay thermal;
    thermal.recover();
    assert(thermal.step(5500)==5000);
    for (int i=0;i<180;++i) {
        assert(thermal.step(5500,128)==2400 && thermal.last==-3100);
        assert(thermal.peak.warning_ceiling()==2400);
    }
    for (int i=0;i<125;++i) assert(thermal.step(5500)==2400);
    thermal.recover();
    assert(thermal.step(5500)==5000 && thermal.cfg.max_discharge_w==5000);
    assert(thermal.step(5500,128)==2400);
    thermal.solid=128;
    assert(thermal.step(5500)==0 && (thermal.command.flags & ess::FLAG_NO_FEED_IN));
    thermal.solid=0;
    assert(thermal.step(5500,128)==0); // solid -> flashing cannot restart output immediately
    const int at_warning[] = {3199,3200,3201};
    for (int watts : at_warning) {
        Replay boundary;
        boundary.recover();
        assert(boundary.step(watts,128)==(watts>3200 ? 2400 : 0));
    }
    Replay failed_thermal;
    const int owner_limits[] = {5000,3000,-1,0};
    for (int owner : owner_limits) {
        Replay retry;
        retry.cfg.max_discharge_w=owner;
        retry.recover();
        const int limit = owner<0 ? 2000 : (owner<4000 ? owner : 4000)/2;
        for (int i=0;i<8;++i) assert(retry.step(1800,128)==0);
        assert(retry.peak.low_heat()==ess::LowHeat::WAIT_CLEAR);
        retry.peak.restore_low_heat(uint8_t(retry.peak.low_heat()));
        assert(retry.step(1800,128)==0);
        for(int i=0;i<3;++i) assert(retry.step(1800)==0);
        assert(retry.step(1800,128)==0); // brief clear was the same episode
        for(int i=0;i<3;++i) assert(retry.step(1800,0,true)==0);
        for(int i=0;i<10;++i) retry.step(3500);
        assert(retry.cap==limit && retry.last==limit-3500);
        retry.peak.restore_low_heat(uint8_t(retry.peak.low_heat()));
        retry.recover();
        assert(retry.step(4500)==limit); // clear warnings and a reboot cannot restore full support
        assert(retry.step(4500,128)==0);
        assert(retry.peak.low_heat()==ess::LowHeat::LOCKED && !retry.peak.can_reset_heat(retry.now));
        retry.peak.restore_low_heat(uint8_t(retry.peak.low_heat()));
        retry.recover();
        assert(retry.step(4500)==0 && retry.peak.can_reset_heat(retry.now));
        retry.peak.restore_low_heat(0); // explicit inspection acknowledgement
        retry.recover();
        assert(retry.peak.low_heat()==ess::LowHeat::NORMAL && retry.cfg.max_discharge_w==owner);
    }
    failed_thermal.recover();
    failed_thermal.converter_override=-4500;
    for (int i=0;i<4;++i) assert(failed_thermal.step(5500,128)==2400);
    assert(failed_thermal.step(5500,128)==0);
    Replay stale_thermal;
    stale_thermal.recover();
    assert(stale_thermal.step(5500,128)==2400);
    stale_thermal.stale_power=true;
    assert(stale_thermal.step(5500,128)==0);
    Replay lower;
    lower.cfg.max_discharge_w=1800;
    lower.converter_override=-4000; // a lowered setting need not have taken effect yet
    assert(lower.step(5500,128)==1800);
    Replay lost;
    lost.recover();
    lost.step(5500);
    assert(lost.step(5500,32)==4000);
    lost.stale_power=true;
    assert(lost.step(5500,32)==0);
    Replay failed;
    failed.recover();
    failed.step(5500);
    failed.converter_override=-5000;
    for(int i=0;i<4;++i) assert(failed.step(5500,32)==4000);
    assert(failed.step(5500)==0); // even a clear LED cannot confirm a failed power reduction
    assert(failed.cfg.max_discharge_w==5000);
    puts("5500 W load: 5000 W battery + 500 W grid for 10 s, then 4000 + 1500 W.");
    puts("Overload: 4000, 3000, 2000, 1000, 0 W at two-second intervals; 3200 -> 2200 W and hold on clear.");
    puts("Flashing temperature: 3200 W -> 0; 3201 W -> 2400; 5500 W load -> 2400 W support + 3100 W grid.");
    puts("Persistent prealarm, recovery, solid alarm, failed readback, stale data and other profiles passed.");
    puts("Low-load retry ceilings 2000/1500/2000/0 W; warning chatter, lost readings, recurrence lockout, reboot restore and inspection reset passed.");
}
