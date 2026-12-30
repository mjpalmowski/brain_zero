#include "ess_policy.h"

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace ess {

namespace {

// batterylife.py's constants
constexpr float SOC_SWITCH_OFFSET = 3, SOC_SWITCH_INCREMENT = 5, LOW_SOC_CHARGE_OFFSET = 5;
constexpr float ABSORPTION_LEVEL = 85, FLOAT_LEVEL = 95, SOC_SWITCH_MAX = ABSORPTION_LEVEL - SOC_SWITCH_INCREMENT;
constexpr int64_t FORCE_CHARGE_INTERVAL_S = 24 * 3600;
constexpr uint8_t REACHED_FLOAT = 1, REACHED_ABSORPTION = 2, REACHED_DISCHARGED = 4;
// schedule.py's: within this many % below the target, charging stays as it was
constexpr float SCHEDULE_HYSTERESIS = 5;

float bound(float lo, float v, float hi) { return v < lo ? lo : v > hi ? hi : v; }
int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
int max_of(int a, int b) { return a > b ? a : b; }

bool is_schedule_day(int day, int wday, int mday) {
    if (day < DAY_EVERY) return wday == day;
    switch (day) {
    case DAY_EVERY: return true;
    case DAY_WEEKDAYS: return wday >= 1 && wday <= 5;
    case DAY_WEEKENDS: return wday == 0 || wday == 6;
    default: return mday == 1;  // monthly
    }
}

// "import 50 W", "export 10 W": a grid power in Venus's sign (+ = import) in words.
void grid_words(int w, char *out, size_t cap) {
    if (w == 0) {
        snprintf(out, cap, "0 W");
    } else {
        snprintf(out, cap, "%s %d W", w > 0 ? "import" : "export", w > 0 ? w : -w);
    }
}

void append(char *out, size_t cap, const char *fmt, ...) {
    size_t n = strlen(out);
    if (n + 1 >= cap) return;
    va_list a;
    va_start(a, fmt);
    vsnprintf(out + n, cap - n, fmt, a);
    va_end(a);
}

}  // namespace

const char *state_name(uint8_t state) {
    switch (state) {
    case BL_DISABLED: return "BatteryLife disabled";
    case BL_RESTART: return "restarting";
    case BL_DEFAULT: return "self-consumption";
    case BL_ABSORPTION: return "self-consumption, absorption level";
    case BL_FLOAT: return "self-consumption, float level";
    case BL_DISCHARGED: return "discharge disabled: SOC at the BatteryLife limit";
    case BL_FORCE_CHARGE: return "slow charge: a day at the SOC limit";
    case BL_SUSTAIN: return "sustain";
    case BL_LOW_SOC_CHARGE: return "recharge: 5 % below the minimum SOC";
    case KEEP_CHARGED: return "keep batteries charged";
    case SOC_GUARD_DEFAULT: return "self-consumption";
    case SOC_GUARD_DISCHARGED: return "discharge disabled: minimum SOC reached";
    case SOC_GUARD_LOW_SOC_CHARGE: return "recharge: 5 % below the minimum SOC";
    default: return "unknown";
    }
}

const char *mode_name(Mode mode) {
    switch (mode) {
    case Mode::OPTIMIZED_BATTERYLIFE: return "optimized with BatteryLife";
    case Mode::OPTIMIZED: return "optimized without BatteryLife";
    case Mode::KEEP_CHARGED: return "keep batteries charged";
    case Mode::EXTERNAL_CONTROL: return "external control";
    default: return "unknown";
    }
}

int active_window(const Schedule *schedules, int n, const struct tm &t, int *start_day) {
    int now_s = t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec;
    for (int i = 0; i < n; i++) {
        const Schedule &w = schedules[i];
        if (!w.enabled || w.duration_s <= 0) continue;
        for (int back = 0; back <= 1; back++) {  // started today, or yesterday and still running
            int wday = (t.tm_wday + 7 - back) % 7;
            int mday = t.tm_mday - back;  // yesterday was the 1st exactly when today is the 2nd
            if (!is_schedule_day(w.day, wday, mday)) continue;
            int32_t since = back * 86400 + now_s - w.start_s;
            if (since >= 0 && since < w.duration_s) {
                if (start_day) {
                    int year = t.tm_year + 1900, day = t.tm_yday - back;
                    if (day < 0) {
                        --year;
                        day = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 365 : 364;
                    }
                    *start_day = year * 366 + day;
                }
                return i;
            }
        }
    }
    return -1;
}

// ---------------------------------------------------------------- BatteryLife

void Policy::set_state(uint8_t st) {
    if (memory.state == st) return;
    memory.state = st;
    changed_ = true;
}

void Policy::set_flags(uint8_t f) {
    if (memory.flags == f) return;
    memory.flags = f;
    changed_ = true;
}

void Policy::set_discharged_at(const Inputs &in) {
    int64_t t = in.clock_valid ? in.utc : 0;  // without a clock, the daily check sets it later
    if (memory.discharged_at == t) return;
    memory.discharged_at = t;
    changed_ = true;
}

float Policy::active_soc_limit(const Settings &s) const {
    if (s.min_soc > SOC_SWITCH_MAX) return s.min_soc;
    return bound(0, memory.soc_limit > s.min_soc ? memory.soc_limit : s.min_soc, SOC_SWITCH_MAX);
}

void Policy::adjust_soc_limit(const Settings &s, float delta) {
    float limit = bound(0, (memory.soc_limit > s.min_soc ? memory.soc_limit : s.min_soc) + delta, SOC_SWITCH_MAX);
    if (limit == memory.soc_limit) return;
    memory.soc_limit = limit;
    changed_ = true;
}

void Policy::on_discharged(const Settings &s, const Inputs &in) {
    if (!(memory.flags & REACHED_DISCHARGED)) {
        set_flags(memory.flags | REACHED_DISCHARGED);
        adjust_soc_limit(s, SOC_SWITCH_INCREMENT);
    }
    set_discharged_at(in);
}

void Policy::on_absorption(const Settings &s) {
    if (memory.flags & REACHED_ABSORPTION) return;
    set_flags(memory.flags | REACHED_ABSORPTION);
    adjust_soc_limit(s, -SOC_SWITCH_INCREMENT);
}

void Policy::on_float(const Settings &s) {
    float offset = 0;
    uint8_t f = memory.flags;
    if (!(f & REACHED_ABSORPTION)) {
        offset -= SOC_SWITCH_INCREMENT;
        f |= REACHED_ABSORPTION;
    }
    if (!(f & REACHED_FLOAT)) {
        offset -= SOC_SWITCH_INCREMENT;
        f |= REACHED_FLOAT;
    }
    set_flags(f);
    adjust_soc_limit(s, offset);
}

// One step of Venus's state machine (batterylife.py's _map); returns `st` to stay.
uint8_t Policy::next_state(const Settings &s, const Inputs &in, uint8_t st) {
    const float soc = in.soc, minsoc = s.min_soc;
    const bool sustain = false;  // the Multi's own sustain flag (/Hub4/Sustain): not read from the bus
    const float limit = active_soc_limit(s);
    const bool low = sustain || (limit > 0 && soc <= limit && soc < 100);
    switch (st) {
    case BL_DISABLED: return BL_RESTART;  // the ESS assistant is there
    case BL_RESTART:
        if (low) return sustain ? BL_SUSTAIN : BL_DISCHARGED;
        if (soc >= FLOAT_LEVEL) return BL_FLOAT;
        if (soc >= ABSORPTION_LEVEL) return BL_ABSORPTION;
        return BL_DEFAULT;
    case BL_DEFAULT:
    case BL_ABSORPTION:
    case BL_FLOAT:
        if (low) {
            on_discharged(s, in);
            return sustain ? BL_SUSTAIN : BL_DISCHARGED;
        }
        if (st == BL_DEFAULT) {
            if (soc >= FLOAT_LEVEL) {
                on_float(s);
                return BL_FLOAT;
            }
            if (soc >= ABSORPTION_LEVEL) {
                on_absorption(s);
                return BL_ABSORPTION;
            }
        } else if (st == BL_ABSORPTION) {
            if (soc > FLOAT_LEVEL) {
                on_float(s);
                return BL_FLOAT;
            }
            if (soc < ABSORPTION_LEVEL - SOC_SWITCH_OFFSET) return BL_DEFAULT;
        } else if (soc < FLOAT_LEVEL - SOC_SWITCH_OFFSET) {
            return BL_ABSORPTION;
        }
        return st;
    case BL_DISCHARGED:
    case BL_SUSTAIN:
        if (!sustain && (soc > limit + SOC_SWITCH_OFFSET || soc >= 100)) return BL_DEFAULT;
        if (soc <= minsoc - LOW_SOC_CHARGE_OFFSET) return BL_LOW_SOC_CHARGE;
        return st;
    case BL_LOW_SOC_CHARGE: {
        // Back to the minimum SOC, or to 3 % if that is lower (a minimum of 0 % recharges from 0 %).
        float back = minsoc > SOC_SWITCH_OFFSET ? minsoc : SOC_SWITCH_OFFSET;
        if (soc < (back < 100 ? back : 100)) return st;
        if (memory.discharged_at != 0 && in.clock_valid && in.utc - memory.discharged_at > FORCE_CHARGE_INTERVAL_S) {
            return BL_FORCE_CHARGE;
        }
        return BL_DISCHARGED;
    }
    case BL_FORCE_CHARGE:
        if (!sustain && (soc > limit || soc >= 100)) {
            set_discharged_at(in);
            return BL_DISCHARGED;
        }
        if (soc <= minsoc - LOW_SOC_CHARGE_OFFSET) return BL_LOW_SOC_CHARGE;
        return st;
    case KEEP_CHARGED: return st;
    case SOC_GUARD_DEFAULT:
        if (soc < 100 && minsoc > 0 && soc <= minsoc) return SOC_GUARD_DISCHARGED;
        return st;
    case SOC_GUARD_DISCHARGED:
        if (soc >= (minsoc + SOC_SWITCH_OFFSET < 100 ? minsoc + SOC_SWITCH_OFFSET : 100)) return SOC_GUARD_DEFAULT;
        if (soc <= minsoc - LOW_SOC_CHARGE_OFFSET) return SOC_GUARD_LOW_SOC_CHARGE;
        return st;
    case SOC_GUARD_LOW_SOC_CHARGE:
        if (soc >= (minsoc < 100 ? minsoc : 100)) return SOC_GUARD_DISCHARGED;
        return st;
    default: return BL_DEFAULT;
    }
}

void Policy::step_states(const Settings &s, const Inputs &in) {
    // The mode picks the state machine, as Venus's menu does by writing the state.
    uint8_t st = memory.state;
    switch (s.mode) {
    case Mode::KEEP_CHARGED: st = KEEP_CHARGED; break;
    case Mode::OPTIMIZED:
        if (st < SOC_GUARD_DEFAULT || st > SOC_GUARD_LOW_SOC_CHARGE) st = SOC_GUARD_DEFAULT;
        break;
    case Mode::OPTIMIZED_BATTERYLIFE:
        if (st == BL_DISABLED || st >= KEEP_CHARGED) st = BL_RESTART;
        break;
    default: return;  // external control: Venus's states stand still
    }
    // Venus's 15-minute timer: in the day's first quarter hour BatteryLife forgets the levels it
    // reached, and a day at the SOC limit raises it and starts a slow charge.
    if (in.clock_valid && in.local.tm_hour == 0 && in.local.tm_min < 15 && reset_day_ != in.local.tm_yday) {
        reset_day_ = in.local.tm_yday;
        set_flags(0);
    }
    if ((st == BL_DISCHARGED || st == BL_SUSTAIN) && in.clock_valid) {
        if (memory.discharged_at == 0) {
            set_discharged_at(in);
        } else if (in.utc - memory.discharged_at > FORCE_CHARGE_INTERVAL_S) {
            adjust_soc_limit(s, SOC_SWITCH_INCREMENT);
            st = BL_FORCE_CHARGE;
        }
    }
    // Up to five steps at once, as Venus: a restart at a very low SOC goes straight to recharging.
    if (in.soc_valid && in.soc_settled) {
        for (int i = 0; i < 5; i++) {
            uint8_t next = next_state(s, in, st);
            if (next == st) break;
            st = next;
        }
    }
    set_state(st);
}

// ---------------------------------------------------------------- the setpoint

void Policy::restore_voltage_hold(uint16_t cv, bool latched) {
    voltage_threshold_cv_ = cv;
    voltage_latched_ = cv != 0 && latched;
    low_since_ = last_low_sample_ = -1;
#ifdef BRAIN_ZERO_BLE
    high_since_ = last_high_sample_ = -1;
#endif
}

void Policy::update_voltage_hold(const Settings &s, const Inputs &in, bool charge_window) {
    if (voltage_threshold_cv_ != s.voltage_hold_cv) restore_voltage_hold(s.voltage_hold_cv, false);
    if (s.enabled && charge_window) voltage_latched_ = false;
#ifdef BRAIN_ZERO_BLE
    const bool sample = in.voltage_at >= 0 && in.now >= in.voltage_at && in.now - in.voltage_at < HOLD_SAMPLE_MAX_US &&
                        in.bat_v > 0;
    if (voltage_latched_) {
        // Release early once the battery stays above the release voltage, if one is set.
        const bool high = s.enabled && s.voltage_release_cv > voltage_threshold_cv_ && sample &&
                          in.bat_v > s.voltage_release_cv / 100.0f;
        if (!high) {
            high_since_ = last_high_sample_ = -1;
            return;
        }
        if (last_high_sample_ < 0 || in.voltage_at < last_high_sample_ ||
            in.voltage_at - last_high_sample_ >= HOLD_SAMPLE_MAX_US) high_since_ = in.voltage_at;
        last_high_sample_ = in.voltage_at;
        if (in.voltage_at - high_since_ >= RELEASE_DELAY_US) {
            voltage_latched_ = false;
            low_since_ = last_low_sample_ = -1;
            high_since_ = last_high_sample_ = -1;
        }
        return;
    }
    high_since_ = last_high_sample_ = -1;
    const bool low = s.enabled && voltage_threshold_cv_ && !charge_window && sample &&
                     in.bat_v <= voltage_threshold_cv_ / 100.0f;
#else
    if (voltage_latched_) return;
    const bool low = s.enabled && voltage_threshold_cv_ && !charge_window &&
                     in.voltage_at >= 0 && in.now >= in.voltage_at && in.now - in.voltage_at < HOLD_SAMPLE_MAX_US &&
                     in.bat_v > 0 && in.bat_v <= voltage_threshold_cv_ / 100.0f;
#endif
    if (!low) {
        low_since_ = last_low_sample_ = -1;
        return;
    }
    if (last_low_sample_ < 0 || in.voltage_at < last_low_sample_ ||
        in.voltage_at - last_low_sample_ >= HOLD_SAMPLE_MAX_US) low_since_ = in.voltage_at;
    last_low_sample_ = in.voltage_at;
    voltage_latched_ = in.voltage_at - low_since_ >= HOLD_DELAY_US;
}

Decision Policy::decide(const Settings &s, const Inputs &in, int last_w, float ct_site_demand_w) {
    Decision d;
    step_states(s, in);
    d.state = memory.state;
    d.write = s.enabled;
    const bool local_schedule = in.clock_valid && s.mode != Mode::KEEP_CHARGED && s.mode != Mode::EXTERNAL_CONTROL;
    int start_day = -1;
    const int window = local_schedule ? active_window(s.schedule, SCHEDULES, in.local, &start_day) : -1;
    if (grid_hold_window_ != window || grid_hold_day_ != start_day) {
        reset_schedule_hold();
        grid_hold_window_ = window;
        grid_hold_day_ = start_day;
    }
    if (!s.enabled || window < 0 || !s.grid_after_target(window)) schedule_grid_hold_ = false;
    else if (in.soc_valid && in.soc_settled && in.soc >= s.schedule[window].soc) schedule_grid_hold_ = true;
    d.grid_hold = s.enabled && (in.grid_hold || schedule_grid_hold_);
    const bool charge_window = in.charge_window || (window >= 0 && s.max_charge_w != 0);
    update_voltage_hold(s, in, charge_window);
    d.charge_inhibited = s.enabled && s.voltage_hold_cv && !charge_window;
    d.voltage_hold = d.charge_inhibited && voltage_latched_;
    d.charge_inhibited |= s.enabled && s.block_grid_charge;
    const bool hold = d.grid_hold || d.voltage_hold;
    // Leave room for the power limits in the integer setpoint arithmetic.
    const float demand = s.grid_ct ? ct_site_demand_w : in.acout_w;
    const bool power_known = (s.grid_ct || in.power_valid) && isfinite(demand) &&
                             double(demand) > double(INT_MIN) + HARD_MAX_W &&
                             double(demand) <= double(INT_MAX) - HARD_MAX_W;
    if (s.grid_ct && !power_known) {
        d.flags |= FLAG_NO_CHARGE | FLAG_NO_FEED_IN;
        snprintf(d.why, sizeof d.why, "Waiting for single-phase grid CT readings");
        return d;
    }
    const int out = power_known ? (int)lroundf(demand) : 0;
#ifdef BRAIN_ZERO_BLE
    // No charging from the grid outside the charge windows, nor once a window's target holds the
    // grid. Surplus on AC-out may still charge the battery: the setpoint never imports more than
    // the loads draw. Without an AC-out reading the two cannot be told apart, so then the
    // no-charge flag stops all charging, as before.
    const bool no_grid_charge = d.charge_inhibited || schedule_grid_hold_;
    const int grid_charge_floor = -max_of(out, 0);  // on the bus: import at most the loads
#endif
    uint16_t flags = FLAG_NO_DC_PV_FEED_IN;
#ifdef BRAIN_ZERO_BLE
    if (no_grid_charge && !power_known) flags |= FLAG_NO_CHARGE;
#else
    if (d.charge_inhibited || schedule_grid_hold_) flags |= FLAG_NO_CHARGE;
#endif
    char grid[24];
    grid_words(s.grid_setpoint_w, grid, sizeof grid);
    int sp = -s.grid_setpoint_w;  // on the bus, + = export
    const char *bound_by = nullptr;  // the last limit that moved the setpoint

    if (s.mode == Mode::EXTERNAL_CONTROL && !hold) {
        if (s.ext_no_charge) flags |= FLAG_NO_CHARGE;
        if (s.ext_no_feed_in) flags |= FLAG_NO_FEED_IN;
        snprintf(d.why, sizeof d.why, "external control: %s", grid);
        force_charge_ = false;
    } else {
        bool no_discharge = false;
        int charge_w = -1;                     // charge at this power from the grid, if >= 0
        int discharge_w = s.max_discharge_w;   // -1 = no limit
        const int max_charge = s.max_charge_w >= 0 ? s.max_charge_w : HARD_MAX_W;
        snprintf(d.why, sizeof d.why, "grid setpoint, %s", grid);
        if (memory.state < KEEP_CHARGED) {
            d.active_soc_limit = active_soc_limit(s);
        } else if (memory.state > KEEP_CHARGED) {
            d.active_soc_limit = s.min_soc;
        }
        if (!in.soc_valid) {
            snprintf(d.why, sizeof d.why, "no SOC yet: grid setpoint, %s", grid);
        } else {
            switch (memory.state) {
            case KEEP_CHARGED:
                charge_w = max_charge;
                no_discharge = true;
                snprintf(d.why, sizeof d.why, "keep batteries charged");
                break;
            case BL_DISCHARGED:
            case BL_SUSTAIN:
            case SOC_GUARD_DISCHARGED:
                no_discharge = true;
                snprintf(d.why, sizeof d.why, "SOC %.1f %% at the %.0f %% limit: no discharge", in.soc, d.active_soc_limit);
                break;
            case BL_FORCE_CHARGE:
            case BL_LOW_SOC_CHARGE:
            case SOC_GUARD_LOW_SOC_CHARGE:
                charge_w = (int)lroundf(SLOW_CHARGE_A * in.bat_v);
                no_discharge = true;
                snprintf(d.why, sizeof d.why, "%s at %d W", state_name(memory.state), charge_w);
                break;
            default: break;
            }
            if (!in.soc_settled && !no_discharge && d.active_soc_limit > 0 && in.soc <= d.active_soc_limit &&
                in.soc < 100) {
                no_discharge = true;  // the safe side while waiting for the next reading
                snprintf(d.why, sizeof d.why, "SOC %.1f %% at the limit, being confirmed: no discharge", in.soc);
            }
        }

        // Scheduled charging: not while keeping the batteries charged, nor without a clock or an SOC.
        const int w = !hold && in.soc_valid ? window : -1;
        if (w >= 0) {
            const Schedule &sc = s.schedule[w];
            auto reached = [&](float soc) { return sc.soc < 100 && soc >= sc.soc; };  // 100 % never counts
            bool force = force_charge_;
            if (reached(in.soc)) {
                force = false;
            } else if (s.grid_after_target(w) || !(hysteresis_ && reached(in.soc + SCHEDULE_HYSTERESIS))) {
                force = true;  // within 5 % below the target it stays as it was
            }
            if (in.soc_settled) force_charge_ = force;
            if (force) {
                charge_w = max_of(charge_w, max_charge);
                snprintf(d.why, sizeof d.why, "scheduled charge %d: to %u %%", w + 1, sc.soc);
            } else if (!(in.soc - sc.soc > 1 && sc.allow_discharge)) {
                // Preserve the legacy 1 W hold unless the owner explicitly enables
                // local DC solar. A zero limit still means a hard discharge stop.
                int ceiling = 1;
#ifdef BRAIN_ZERO_BLE
                if (s.enabled && in.solar_schedule && power_known && out > 0 && !no_discharge &&
                    discharge_w != 0 && charge_w < 0 && in.soc_settled && reached(in.soc) &&
                    in.soc > d.active_soc_limit && in.soc <= 100 && in.charge_guard_w == -1) {
                    // Venus schedule.py uses 80–95% of DC PV as the target margin rises.
                    // Never increase a feed-in request or lift a configured inverter cap.
                    const float share = 0.80f + 0.15f * fminf(1.f, in.soc - sc.soc);
                    const int limit = clamp(out, 1, HARD_MAX_W);
                    ceiling = clamp(int(lroundf(share * clamp(in.solar_w, 0, 40000))), 1, limit);
                    d.solar_hold_w = discharge_w < 0 ? ceiling : clamp(ceiling, 1, discharge_w);
                }
#endif
                if (discharge_w < 0 || discharge_w > ceiling) discharge_w = ceiling;
                snprintf(d.why, sizeof d.why, "scheduled charge %d: holding %u %%", w + 1, sc.soc);
            }
            d.schedule = (int8_t)w;
        } else {
            force_charge_ = false;
        }
        if (in.soc_settled || !in.soc_valid) hysteresis_ = true;

        if (hold) {
            charge_w = 0;
            discharge_w = 0;
            if (schedule_grid_hold_) {
                d.schedule = int8_t(window);
                snprintf(d.why, sizeof d.why, "scheduled charge %d: grid supply until window ends", window + 1);
            } else {
                snprintf(d.why, sizeof d.why, "%s", d.voltage_hold ? "battery voltage hold: grid until next charge window"
                                                                  : "grid supply until schedule ends");
            }
        } else if (d.charge_inhibited && charge_w >= 0) {
            charge_w = -1;
            snprintf(d.why, sizeof d.why, "%s", s.block_grid_charge ? "grid charging blocked" : "battery charging paused until next charge window");
        }

        // The limits that raise the setpoint first, then those that lower it, which win: the feed-in
        // limit over the charge limit, the inverter limit over the import limit.
        // A scheduled charge request is in battery watts. Add only measured
        // conversion loss; the converter and input bounds are applied below.
        const int loss = s.converter_cap && charge_w > 0
            ? clamp(in.charge_loss_w, 0, charge_w / 9) : 0;
        if (charge_w >= 0) {
#ifdef BRAIN_ZERO_BLE
            // In a hold the grid supplies the loads and the battery is not discharged, but surplus
            // on AC-out still charges it rather than being exported.
            sp = -charge_w - loss - (hold ? max_of(out, 0) : out);
#else
            sp = -charge_w - loss - out;
#endif
            d.charging = !hold;
        }
        if (s.max_charge_w >= 0 && -s.max_charge_w - loss - out > sp) {
            sp = -s.max_charge_w - loss - out;
            bound_by = "the charge limit";
        }
        if (s.max_import_w >= 0 && -s.max_import_w > sp) {
            sp = -s.max_import_w;
            bound_by = "the import limit";
        }
        if (discharge_w > 0 && discharge_w - out < sp) {
            sp = discharge_w - out;
            if (discharge_w == s.max_discharge_w) bound_by = "the inverter limit";
        }
        if (s.max_feed_in_w >= 0 && s.max_feed_in_w < sp) {
            sp = s.max_feed_in_w;
            bound_by = "the feed-in limit";
        }
        // Hard stops go in the flag word, as Venus does it: an inverter limit of 0 W, and the SOC
        // states that allow no discharge. Below the SOC limit only "always" peak shaving may still
        // discharge, and only what the import limit needs.
        if (discharge_w == 0) {
            flags |= FLAG_NO_FEED_IN;
            if (s.max_discharge_w == 0) bound_by = "the inverter limit of 0 W";
        } else if (no_discharge) {
            if (s.always_peak_shave && s.max_import_w >= 0 && out > s.max_import_w) {
                sp = -s.max_import_w;
                if (discharge_w > 0 && discharge_w - out < sp) sp = discharge_w - out;
                bound_by = "peak shaving below the SOC limit";
            } else {
                flags |= FLAG_NO_FEED_IN;
            }
        }
#ifdef BRAIN_ZERO_BLE
        if (!power_known && (charge_w >= 0 || s.max_charge_w >= 0 || discharge_w > 0)) {
#else
        if (!in.power_valid && (charge_w >= 0 || s.max_charge_w >= 0 || discharge_w > 0)) {
#endif
            append(d.why, sizeof d.why, ", no AC-out reading");
        }
    }
#ifdef BRAIN_ZERO_BLE
    // A grid setpoint, an external setpoint or a limit that imports more than the loads draw would
    // charge the battery from the grid. The floor is at most 0 W, so it never exceeds a feed-in limit.
    if (no_grid_charge && power_known && sp < grid_charge_floor) sp = grid_charge_floor;
#endif
    if (bound_by) append(d.why, sizeof d.why, ", held by %s", bound_by);

    const int cap = clamp(s.safety_max_w, 0, HARD_MAX_W);
    int lower_bound = -cap, upper_bound = cap;
    if (s.converter_cap) {
        if (in.ac_budget_w < 0 || !power_known) {
            // Never carry an enlarged grid request across a loss of telemetry.
            d.flags = flags | FLAG_NO_CHARGE | FLAG_NO_FEED_IN;
            d.capped = true;
            d.charging = false;
            append(d.why, sizeof d.why, ", waiting for verified AC input");
            return d;
        }
        // Bus sign is export-positive. The converter transfers -(sp + out)
        // watts into the battery. Protect both the target and each ramp step
        // when AC-out changes abruptly or the operator lowers the input limit.
        int import_w = in.ac_budget_w;
        if (s.max_import_w >= 0 && s.max_import_w < import_w) import_w = s.max_import_w;
        // Extra headroom is for passing incoming mains to loads; preserve the export ceiling.
        int export_w = clamp(in.ac_budget_w, 0, cap);
        if (s.max_feed_in_w >= 0 && s.max_feed_in_w < export_w) export_w = s.max_feed_in_w;
        int charge_cap = cap, discharge_cap = cap;
        if (s.max_charge_w >= 0) {
            int loss = d.charging ? clamp(in.charge_loss_w, 0, s.max_charge_w / 9) : 0;
            charge_cap = clamp(s.max_charge_w + loss, 0, cap);
        }
        // With a lower charging threshold, loads may still draw up to the feeder
        // allowance. Removing charger headroom must not request battery discharge.
        const int charge_import_w = s.charge_input_da < 0 ? import_w : clamp(in.charging_import_w, 0, import_w);
        const bool limited_by_charge_input = sp < -charge_import_w && sp < -out;
        charge_cap = clamp(charge_import_w - out, 0, charge_cap);
        if (s.max_discharge_w >= 0) discharge_cap = clamp(s.max_discharge_w, 0, cap);
        lower_bound = clamp(-out - charge_cap, -import_w, export_w);
        upper_bound = clamp(-out + discharge_cap, -import_w, export_w);
        d.target_w = clamp(sp, lower_bound, upper_bound);
        d.setpoint_w = clamp(last_w + clamp(d.target_w - last_w, -RAMP_W, RAMP_W), lower_bound, upper_bound);
        if (out >= charge_import_w) {
            // At the input allowance, stop charging. A grid import target below
            // the load requests battery support only if ESS permits discharge.
            flags |= FLAG_NO_CHARGE;
            d.charging = false;
        }
        // With no feasible setpoint (e.g. house load alone exceeds input plus
        // converter capacity), leave excess load to native hardware protection.
        if (discharge_cap == 0 || out - import_w > discharge_cap) flags |= FLAG_NO_FEED_IN;
        if (-out - export_w > charge_cap) flags |= FLAG_NO_CHARGE;
        d.capped = d.target_w != sp;
        if (d.capped) append(d.why, sizeof d.why, ", limited by %s",
                             sp < -import_w ? "AC import allowance" :
                             limited_by_charge_input ? "charging input current" :
                             sp > export_w ? "AC export allowance" : "converter power");
    } else {
        // Legacy grid cap: prevent discharge when the capped import cannot cover loads.
        d.target_w = clamp(sp, -cap, cap);
        if (d.target_w != sp) {
            d.capped = true;
            if (sp < -cap) flags |= FLAG_NO_FEED_IN;
            append(d.why, sizeof d.why, ", capped at %d W", cap);
        }
        d.setpoint_w = clamp(last_w + clamp(d.target_w - last_w, -RAMP_W, RAMP_W), -cap, cap);
        // The legacy setpoint is grid power. Limit the implied converter
        // power separately, including external control and each ramp step.
        if (in.model_charge_w >= 0 && in.model_discharge_w >= 0) {
            if (!power_known) {
                flags |= FLAG_NO_CHARGE | FLAG_NO_FEED_IN;
            } else {
                const int low = -out - in.model_charge_w;
                const int high = -out + in.model_discharge_w;
                if (low > cap || !in.model_charge_w) flags |= FLAG_NO_CHARGE;
                if (high < -cap) flags |= FLAG_NO_FEED_IN;
                lower_bound = clamp(low, -cap, cap);
                upper_bound = clamp(high, -cap, cap);
                d.target_w = clamp(d.target_w, lower_bound, upper_bound);
                d.setpoint_w = clamp(d.setpoint_w, lower_bound, upper_bound);
                d.capped = d.capped || d.target_w != sp;
            }
        }
    }
#ifdef BRAIN_ZERO_BLE
    // Like the no-charge flag it replaces, stopping grid charging does not wait for the ramp.
    if (no_grid_charge && power_known) {
        const int floor_w = clamp(grid_charge_floor, lower_bound, upper_bound);
        d.target_w = max_of(d.target_w, floor_w);
        d.setpoint_w = max_of(d.setpoint_w, floor_w);
    }

    // A cloud or a missing charger must shrink the allowance immediately,
    // even when the previous setpoint is outside one normal ramp step.
    if (d.solar_hold_w >= 0) {
        const int ceiling = d.solar_hold_w - out;
        if (ceiling < lower_bound) flags |= FLAG_NO_FEED_IN;
        upper_bound = clamp(ceiling, lower_bound, upper_bound);
        if (d.setpoint_w > upper_bound) d.setpoint_w = upper_bound;
        if (d.target_w > upper_bound) d.target_w = upper_bound;
    }
    // Battery protection is the final authority, including in external control.
    // It also constrains the ramp: tightening a limit must not leave an old,
    // stronger charge request active while the ordinary ramp catches up.
    if (in.charge_guard_w != -1) {
        bool inhibit = in.charge_guard_w <= 0 || in.charge_guard_w > HARD_MAX_W || !power_known;
        bool limited = inhibit;
        if (!inhibit) {
            // Use the measured fractional AC-out value, rounding towards less
            // charging. On the bus, charge W = -(setpoint W + AC-out W).
            const double lower_w = ceil(-double(in.charge_guard_w) - double(demand));
            // Respect the safety cap and any normal-mode export limit. If the
            // constraints cannot coexist, the no-charge flag is authoritative.
            const int upper_w = s.mode != Mode::EXTERNAL_CONTROL && s.max_feed_in_w >= 0
                                    ? (s.max_feed_in_w < upper_bound ? s.max_feed_in_w : upper_bound) : upper_bound;
            if (lower_w > upper_w) {
                inhibit = limited = true;
            } else if (lower_w > lower_bound) {
                const int minimum_w = int(lower_w);
                limited = d.target_w < minimum_w || d.setpoint_w < minimum_w;
                d.target_w = max_of(d.target_w, minimum_w);
                d.setpoint_w = max_of(d.setpoint_w, minimum_w);
            }
        }
        if (inhibit) {
            flags |= FLAG_NO_CHARGE;
            d.charging = false;
            d.charge_inhibited = true;
        }
        if (limited) snprintf(d.why, sizeof d.why, "%s", power_known ? "Battery charge limit reached"
                                                                   : "Battery data unavailable: charging paused");
    }
#endif
    d.flags = flags;
#ifdef BRAIN_ZERO_BLE
    // Pure readout after all control decisions. Neither value participates in
    // setpoints, battery limits or the state machine. No inferred curtailed PV.
    if (in.solar_w >= 0 && power_known) {
        const int demand_w = max_of(0, out);
        d.shadow_surplus_w = max_of(0, in.solar_w - demand_w);
        if (s.enabled && d.schedule >= 0 && d.charging && !(flags & FLAG_NO_CHARGE) &&
            !d.charge_inhibited && in.soc_valid && in.soc_settled && in.soc > d.active_soc_limit)
            d.shadow_charge_w = max_of(0, -d.target_w - demand_w - in.solar_w);
    }
#endif
    return d;
}

// ---------------------------------------------------------------- settings

bool validate(const Settings &s, char *why, size_t cap) {
    auto limit_ok = [](int w) { return w == -1 || (w >= 0 && w <= HARD_MAX_W); };
    const char *bad = nullptr;
    if ((int)s.mode > (int)Mode::EXTERNAL_CONTROL) {
        bad = "mode must be 0-3";
    } else if (!(s.min_soc >= 0 && s.min_soc <= 100)) {
        bad = "the minimum SOC must be 0-100 %";
    } else if (s.grid_setpoint_w < -HARD_MAX_W || s.grid_setpoint_w > HARD_MAX_W) {
        bad = "grid setpoint outside the supported command range";
    } else if (!limit_ok(s.max_charge_w) || !limit_ok(s.max_discharge_w) || !limit_ok(s.max_feed_in_w) ||
               !limit_ok(s.max_import_w)) {
        bad = "use -1 or a power within the supported command range";
    } else if (s.charge_input_da < -1 || s.charge_input_da > 1000) {
        bad = "charging input-current limit outside its supported range";
    } else if (s.safety_max_w < 0 || s.safety_max_w > HARD_MAX_W) {
        bad = "power cap outside the supported command range";
    } else if (!valid_hold_voltage(s.voltage_hold_cv)) {
        bad = "use a battery threshold within the detected voltage range, or disable it";
#ifdef BRAIN_ZERO_BLE
    } else if (s.voltage_release_cv &&
               (!valid_hold_voltage(s.voltage_release_cv) || s.voltage_release_cv <= s.voltage_hold_cv)) {
        bad = "release voltage must exceed the threshold and be within the detected voltage range";
#endif
    } else if (s.tz[0] == 0 || memchr(s.tz, 0, sizeof s.tz) == nullptr) {
        bad = "the time zone must be a POSIX TZ string of up to 47 characters";
    }
    for (const char *c = s.tz; !bad && *c; c++) {
        if (*c <= 0x20 || *c >= 0x7F || *c == '"' || *c == '\\') {
            bad = "the time zone must be a POSIX TZ string without spaces, quotes or backslashes";
        }
    }
    for (int i = 0; !bad && i < SCHEDULES; i++) {
        const Schedule &sc = s.schedule[i];
        if (sc.day > DAY_MONTHLY) {
            bad = "a schedule's day must be 0-10";
        } else if (sc.start_s < 0 || sc.start_s >= 86400) {
            bad = "a schedule's start must be 00:00-23:59";
        } else if (sc.duration_s < 0 || sc.duration_s > 86400) {
            bad = "a schedule's duration must be 0-24 h";
        } else if (sc.soc > 100) {
            bad = "a schedule's SOC must be 0-100 %";
        }
    }
    if (bad && cap) snprintf(why, cap, "%s", bad);
    return bad == nullptr;
}

}  // namespace ess
