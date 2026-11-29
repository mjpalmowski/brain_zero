#include "ess_lease.h"
#include "ess_ac_budget.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits.h>

namespace {
constexpr char OWNER[] = "0123456789abcdef0123456789abcdef";
constexpr char OTHER[] = "fedcba9876543210fedcba9876543210";
constexpr int64_t SECOND = 1000000, START = 5000000;

ess::Inputs inputs(bool soc = true) {
    ess::Inputs value;
    value.clock_valid = true;
    value.utc = 1794387600;
    value.local.tm_wday = 3;
    value.local.tm_hour = 23;
    value.local.tm_min = 45;
    value.soc_valid = soc;
    value.soc = 50;
    value.power_valid = true;
    value.acout_w = 500;
    value.bat_v = 53;
    value.now = START;
    value.voltage_at = START;
    return value;
}

ess::Settings settings() {
    ess::Settings value;
    value.enabled = true;
    value.mode = ess::Mode::OPTIMIZED;
    value.grid_setpoint_w = -15;
    value.safety_max_w = 5000;
    value.schedule[0].enabled = true;
    value.schedule[0].start_s = 84600;
    value.schedule[0].duration_s = 21600;
    value.schedule[0].soc = 80;
    value.grid_after_target(0, true);
    return value;
}
}

int main() {
    {
        auto legacy = settings();
        legacy.reserved_dc_pv_feed_in = true;
        for (int mode = 0; mode <= int(ess::Mode::EXTERNAL_CONTROL); ++mode) {
            legacy.mode = static_cast<ess::Mode>(mode);
            ess::Policy policy;
            assert(policy.decide(legacy, inputs(), 0).flags & ess::FLAG_NO_DC_PV_FEED_IN);
        }
    }
    {
        ess::Settings old_grid;
        old_grid.safety_max_w = 2000;
        old_grid.max_import_w = 1200;
        ess::retire_shared_limit(old_grid, false);
        assert(old_grid.max_import_w == 1200 && old_grid.max_feed_in_w == 2000);
        assert(old_grid.max_discharge_w == -1 && old_grid.converter_cap);
        ess::Settings old_converter;
        old_converter.safety_max_w = 900;
        old_converter.max_discharge_w = 0;
        ess::retire_shared_limit(old_converter, true);
        assert(old_converter.max_charge_w == 900 && old_converter.max_discharge_w == 0);
        old_converter.max_charge_w = 1500;
        ess::retire_shared_limit(old_converter, true);
        assert(old_converter.max_charge_w == 1500 && old_converter.safety_max_w == ess::HARD_MAX_W);
    }
    {
        ess_lease::Lease lease;
        assert(!lease.active(START) && !lease.view(START).id[0]);
        assert(lease.set(nullptr, 15, 2500, START));
        for (const char *bad : {"", "contains-hyphen", "ABCDEF", "ggg", "01234567890123456789012345678901234567890"})
            assert(lease.set(bad, 15, 2500, START));
        assert(lease.set(OWNER, 4, 2500, START));
        assert(lease.set(OWNER, 61, 2500, START));
        assert(lease.set(OWNER, 15, -1, START));
        assert(lease.set(OWNER, 15, 5001, START));
        assert(lease.set(OWNER, 15, 2500, -1));
        assert(lease.set(OWNER, 60, 2500, INT64_MAX - SECOND));
        assert(!lease.active(START));
        assert(!lease.set(OWNER, 15, 2500, START));
        assert(lease.view(START).remaining_s == 15);
        assert(lease.view(START + 1).remaining_s == 15);
        assert(lease.view(START + 14 * SECOND).remaining_s == 1);
        assert(lease.active(START + 15 * SECOND - 1));
        assert(!lease.active(START + 15 * SECOND));
        assert(!lease.active(START - 1));
        assert(!lease.view(START + 15 * SECOND).id[0]);
    }
    {
        ess_lease::Lease lease;
        assert(!lease.set(OWNER, 15, 2500, START));
        assert(lease.set(OTHER, 60, 5000, START + SECOND));
        assert(lease.clear(OTHER, START + SECOND));
        assert(lease.view(START + SECOND).charge_w == 2500);
        assert(lease.view(START + SECOND).remaining_s == 14);
        assert(!lease.set(OWNER, 20, 1000, START + 10 * SECOND));
        assert(lease.active(START + 29 * SECOND));
        assert(!lease.active(START + 30 * SECOND));
        assert(!lease.set(OTHER, 5, 0, START + 30 * SECOND));
        assert(!strcmp(lease.view(START + 30 * SECOND).id, OTHER));
        assert(lease.clear(OWNER, START + 31 * SECOND));
        assert(!lease.clear(OTHER, START + 31 * SECOND));
        assert(!lease.clear(OWNER, START + 32 * SECOND));
        assert(!lease.active(START + 32 * SECOND));
        assert(!lease.set(OWNER, 5, 5000, INT64_MAX - 5 * SECOND));
        assert(lease.active(INT64_MAX - 1) && !lease.active(INT64_MAX));
    }
    {
        ess_lease::Lease lease;
        auto base = settings();
        base.max_charge_w = 2500;
        base.max_discharge_w = 1500;
        assert(!lease.set(OWNER, 15, 3000, START));
        const auto effective = lease.effective(base, START);
        assert(effective.enabled && effective.mode == ess::Mode::KEEP_CHARGED);
        assert(effective.max_charge_w == 2500 && effective.max_discharge_w == 0);
        for (const auto &window : effective.schedule) assert(!window.enabled);
        assert(base.mode == ess::Mode::OPTIMIZED && base.max_charge_w == 2500 && base.max_discharge_w == 1500);
        assert(base.schedule[0].enabled && base.schedule[0].start_s == 84600 && base.schedule[0].duration_s == 21600);
        assert(base.grid_after_target(0));
        assert(lease.charge_window(base, START));
        auto in = inputs();
        in.charge_window = lease.charge_window(base, START);
        ess::Policy policy;
        const auto active = policy.decide(effective, in, 0);
        assert(active.write && active.charging && active.schedule == -1);
        assert(active.target_w == -3000 && (active.flags & ess::FLAG_NO_FEED_IN));
        const auto restored = lease.effective(base, START + 15 * SECOND);
        assert(restored.mode == base.mode && restored.max_charge_w == base.max_charge_w);
        assert(restored.max_discharge_w == base.max_discharge_w && restored.schedule[0].enabled);
        in.charge_window = lease.charge_window(base, START + 15 * SECOND);
        assert(!in.charge_window);
        const auto resumed = policy.decide(restored, in, 0);
        assert(resumed.schedule == 0); // ordinary overnight window resumes after lease expiry
    }
    {
        ess_lease::Lease lease;
        auto base = settings();
        base.safety_max_w = 2000;
        base.max_import_w = 1700;
        assert(!lease.set(OWNER, 15, 5000, START));
        const auto effective = lease.effective(base, START);
        auto in = inputs();
        in.charge_window = lease.charge_window(base, START);
        ess::Policy policy;
        auto decision = policy.decide(effective, in, 0);
        assert(decision.target_w == -1700); // existing global import limit stays authoritative
        auto uncapped_import = effective;
        uncapped_import.max_import_w = -1;
        decision = policy.decide(uncapped_import, in, 0);
        assert(decision.target_w == -2000 && decision.capped); // existing safety cap stays authoritative
        base.enabled = false;
        assert(!lease.charge_window(base, START));
        assert(!policy.decide(lease.effective(base, START), in, 0).write);
    }
    {
        ess_lease::Lease lease;
        auto base = settings();
        base.max_charge_w = -1;
        assert(!lease.set(OWNER, 15, 0, START));
        const auto effective = lease.effective(base, START);
        assert(effective.max_charge_w == 0 && effective.max_discharge_w == 0);
        assert(!lease.charge_window(base, START));
        for (bool has_soc : {false, true}) {
            auto in = inputs(has_soc);
            in.grid_hold = lease.active(START) && effective.max_charge_w == 0;
            ess::Policy policy;
            const auto decision = policy.decide(effective, in, 0);
            assert(decision.write && decision.grid_hold && decision.target_w == -500);
            assert(!decision.charging && (decision.flags & ess::FLAG_NO_FEED_IN));
        }
        base.max_charge_w = 0;
        assert(!lease.set(OWNER, 15, 2500, START));
        assert(lease.effective(base, START).max_charge_w == 0);
        assert(!lease.charge_window(base, START)); // global zero cap cannot release a voltage hold
        assert(!lease.clear(OWNER, START));
        assert(lease.effective(base, START).schedule[0].enabled);
    }
    {
        // The current limit is a live RMS limit, including non-active power.
        vebus::State bus;
        auto &ac = bus.ac_monitor;
        bus.last_multi = ac.input_t = START;
        ac.phase_count = ac.input_count = ac.last_input = 1;
        auto &phase = ac.phases[0];
        phase.device_state = 9; phase.t = START; phase.mains_a_known = true;
        phase.mains_v = 230; phase.mains_a = 20;
        bus.limit_a.t = bus.limit_max_a.t = bus.acin_w.t = bus.acout_w.t = START;
        bus.limit_a.v = bus.limit_max_a.v = 50;
        bus.acin_w.v = -4600;
        bus.inverter_firmware=2623563; bus.inverter_firmware_at=START;
        assert(ess::ac_budget(bus, START, START, true).feeder_w == 11500);
        {
            auto updated = bus;
            updated.inverter_firmware = 2623570;
            auto s = settings();
            s.converter_cap = true;
            s.max_charge_w = 3000;
            s.schedule[0].soc = 60;
            ess::Policy policy;
            auto in = inputs();
            in.soc_settled = true;
            const auto budget = ess::ac_budget(updated, START, START, true);
            in.ac_budget_w = budget.feeder_w;
            in.charging_import_w = budget.charging_import_w;
            in.local.tm_hour = 23;
            in.local.tm_min = 29;
            assert(policy.decide(s, in, 0).schedule == -1);
            in.local.tm_min = 30;
            auto d = policy.decide(s, in, 0);
            assert(d.schedule == 0 && d.write && d.charging && d.target_w == -3500);
            in.local.tm_wday++;
            in.local.tm_mday++;
            in.local.tm_yday++;
            in.local.tm_hour = 5;
            in.local.tm_min = 29;
            in.soc = 60;
            d = policy.decide(s, in, 0);
            assert(d.schedule == 0 && !d.charging && d.grid_hold);
            in.local.tm_min = 30;
            assert(policy.decide(s, in, 0).schedule == -1);
        }
        auto fractional = ess::ac_budget(bus, START, START, true, 375);
        assert(fractional.feeder_w == 11500 && fractional.charging_import_w == 8625);
        assert(ess::ac_budget(bus, START, START, true, 700).charging_import_w == 11500);
        assert(ess::ac_budget(bus, START, START, true, 0).charging_import_w == 0);
        bus.limit_a.v = 32; bus.acin_w.v = -3680; // PF 0.8
        assert(ess::ac_budget(bus, START, START, true).feeder_w == 6822);
        auto reactive = ess::ac_budget(bus, START, START, true, 200);
        assert(reactive.feeder_w == 6822 && reactive.charging_import_w == 3680);
        assert(ess::ac_budget(bus, START, START, false).feeder_w < 0);
        assert(ess::ac_budget(bus, START + 2 * SECOND, START, true).feeder_w < 0);
        assert(ess::ac_budget(bus, START, START + 1, true).feeder_w < 0);
        ac.phase_count = 3;
        assert(ess::ac_budget(bus, START, START, true).feeder_w < 0);
        ac.phase_count = 1; bus.limit_a.v = 0;
        assert(ess::ac_budget(bus, START, START, true).feeder_w == 0);
        bus.limit_a.t = vebus::NEVER;
        assert(ess::ac_budget(bus, START, START, true).feeder_w < 0);
    }
    {
        auto base = settings();
        base.max_charge_w = 3000;
        auto in = inputs();
        in.ac_budget_w = 11500; in.charge_loss_w = 240; in.acout_w = 4280;
        ess::Policy policy;
        auto d = policy.decide(base, in, -4900);
        assert(d.target_w == -5000); // legacy default
        base.converter_cap = true;
        d = policy.decide(base, in, -4900);
        assert(d.target_w == -7520 && d.setpoint_w == -5900 && d.charging);
        // The Bluetooth BMS cap applies after the ramp even when the
        // requested grid import is above the converter safety cap.
        in.charge_guard_w = 750;
        d = policy.decide(base, in, -7520);
        assert(d.setpoint_w == -5030 && d.target_w == -5030);
        in.charge_guard_w = 0;
        d = policy.decide(base, in, -7520);
        assert(!d.charging && d.charge_inhibited && (d.flags & ess::FLAG_NO_CHARGE));
        in.charge_guard_w = -1;
        // The wired feeder alone can supply 8.26 kW of load and 3.24 kW
        // of converter input at 230 V and 50 A.
        in.acout_w = 8260;
        d = policy.decide(base, in, -11500);
        assert(d.target_w == -11500 && d.setpoint_w == -11500 && d.charging);
        in.acout_w = 4280;
        // Vary only the optional charging threshold. At 230 V a 37.5 A
        // threshold leaves 5 A for charging when AC-out already draws 32.5 A.
        base.charge_input_da = 375;
        in.charging_import_w = 8625;
        in.acout_w = 7475;
        d = policy.decide(base, in, -11500);
        assert(d.target_w == -8625 && d.setpoint_w == -8625 && d.charging);
        in.acout_w = 8625;
        d = policy.decide(base, in, -8625);
        assert(d.target_w == -8625 && !d.charging && (d.flags & ess::FLAG_NO_CHARGE));
        in.acout_w = 9000;
        d = policy.decide(base, in, -8625);
        assert(d.target_w == -9000 && !d.charging && (d.flags & ess::FLAG_NO_CHARGE));
        in.acout_w = 4280;
        d = policy.decide(base, in, -9000);
        assert(d.target_w == -7520 && d.charging && !(d.flags & ess::FLAG_NO_CHARGE));
        base.charge_input_da = -1;
        base.max_charge_w = 2500;
        assert(policy.decide(base, in, -7500).target_w == -7020);
        base.max_charge_w = 3000;
        in.acout_w = 6000;
        assert(policy.decide(base, in, -7520).target_w == -9240);
        in.ac_budget_w = 7360;
        d = policy.decide(base, in, -9240);
        assert(d.target_w == -7360 && d.setpoint_w == -7360 && d.charging);
        in.acout_w = 8000;
        d = policy.decide(base, in, -7360);
        assert(d.target_w == -7360 && !d.charging && (d.flags & ess::FLAG_NO_CHARGE));
        // With a 50 A input at 230 V, a 12.65 kW load requests 1.15 kW
        // of battery support. A discharge prohibition must survive that request.
        in.ac_budget_w = 11500;
        in.acout_w = 12650;
        d = policy.decide(base, in, -11500);
        assert(d.target_w == -11500 && d.setpoint_w == -11500);
        assert(!d.charging && (d.flags & ess::FLAG_NO_CHARGE));
        assert(!(d.flags & ess::FLAG_NO_FEED_IN));
        base.max_discharge_w = 0;
        d = policy.decide(base, in, -11500);
        assert(!d.charging && (d.flags & ess::FLAG_NO_CHARGE) && (d.flags & ess::FLAG_NO_FEED_IN));
        base.max_discharge_w = -1;
        in.acout_w = 0; // abrupt loss of the pass-through load
        assert(policy.decide(base, in, -9240).setpoint_w == -3240);
        auto self = base;
        self.schedule[0].enabled = false;
        in.acout_w = 6000; in.ac_budget_w = 11500;
        d = policy.decide(self, in, 0);
        assert(d.target_w == -1000); // at most 5 kW inverter contribution to a 6 kW load
        base.safety_max_w = 2000; in.acout_w = 1000;
        assert(policy.decide(base, in, -3240).target_w == -3000);
        base.max_import_w = 2500;
        assert(policy.decide(base, in, -3000).setpoint_w == -2500);
        in.ac_budget_w = -1;
        d = policy.decide(base, in, -7520);
        assert(d.target_w == 0 && d.setpoint_w == 0 && !d.charging &&
               (d.flags & ess::FLAG_NO_CHARGE) && (d.flags & ess::FLAG_NO_FEED_IN));
        in.ac_budget_w = 11500; in.power_valid = false;
        assert(!policy.decide(base, in, -7520).charging);
    }
    puts("Temporary ESS lease and pass-through checks passed");
}
