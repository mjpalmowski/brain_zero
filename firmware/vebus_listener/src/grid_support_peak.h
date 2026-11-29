#pragma once
#include "ess_policy.h"
#include "warning_history.h"
#include <math.h>

namespace ess {
// Grid-connected support only. Charge power and native backup operation use
// their existing paths. A reboot or a gap in observations requires recovery.
class GridSupportPeak {
    int64_t low_since_ = -1, peak_since_ = -1, last_ = -1;
    static constexpr int STEP_W = 1000, READBACK_TOLERANCE_W = 100;
    static constexpr int64_t SETTLE_US = 2000000;
    int held_w_ = -1;
    int64_t step_at_ = -1;
    bool ready_ = false, hard_stop_ = false, thermal_derating_ = false;
    LowHeat low_heat_ = LowHeat::NORMAL;
    int64_t clear_since_ = -1, clear_frame_ = -1;

    void disarm() { low_since_ = peak_since_ = -1; ready_ = false; }

    int reduce(float measured_w, int ceiling_w, int64_t now) {
        // VE.Bus converter power is negative while supplying the AC loads.
        const int target = int(fmaxf(0, fminf(ceiling_w, -measured_w - STEP_W)));
        held_w_ = held_w_ < 0 ? target : int(fminf(target, fmaxf(0, held_w_ - STEP_W)));
        step_at_ = held_w_ > 0 ? now : -1;
        return held_w_;
    }
public:
    int warning_ceiling() const { return hard_stop_ ? 0 : held_w_; }
    LowHeat low_heat() const { return low_heat_; }
    void restore_low_heat(uint8_t value) {
        *this = GridSupportPeak{};
        low_heat_ = value <= uint8_t(LowHeat::LOCKED) ? LowHeat(value) : LowHeat::LOCKED;
    }
    bool can_reset_heat(int64_t now) const {
        return (low_heat_ == LowHeat::RETRY || low_heat_ == LowHeat::LOCKED) &&
               clear_since_ >= 0 && clear_frame_ - clear_since_ >= SETTLE_US &&
               warnings::fresh(clear_frame_, now, SETTLE_US);
    }
    int ceiling(const ModelLimits &limits, int saved_w, bool eligible, const vebus::State &s,
                const faults::Report &fault, int64_t now, int64_t epoch, int owner_w) {
        const int continuous = limits.continuous_w;
        if (continuous < 0 || limits.discharge_w <= continuous || !eligible) {
            disarm();
            clear_since_ = clear_frame_ = -1;
            return continuous;
        }
        if (last_ < 0 || now < last_ || now - last_ >= SETTLE_US || last_ < epoch) {
            disarm();
            if (step_at_ >= 0) { held_w_ = 0; step_at_ = -1; }
        }
        last_ = now;
        const auto live = warnings::decode(s, now, fault);
        const bool overload = live.levels[warnings::OVERLOAD] == warnings::PREALARM;
        const bool hot = live.levels[warnings::TEMPERATURE] == warnings::PREALARM;
        bool stop = false;
        for (int i = 0; i < warnings::KIND_COUNT; ++i) {
            if (i == warnings::OVERLOAD && overload) continue;
            if (i == warnings::TEMPERATURE && hot) continue;
            if (live.levels[i] > warnings::CLEAR) stop = true;
        }
        const bool known = live.leds_known && s.led_t >= epoch;
        const auto fresh = [&](const vebus::Reading &r) {
            return r.t >= epoch && warnings::fresh(r.t,now,2000000) && isfinite(r.v);
        };
        const bool readings_known = known && fresh(s.acout_w) && fresh(s.inverter_w);
        if (low_heat_ == LowHeat::RETRY && known && live.levels[warnings::TEMPERATURE] >= warnings::PREALARM)
            low_heat_ = LowHeat::LOCKED;
        if (low_heat_ == LowHeat::NORMAL && hot && readings_known &&
            !thermal_derating_ && -s.inverter_w.v <= continuous * 0.8)
            low_heat_ = LowHeat::WAIT_CLEAR;
        if (!readings_known || !warnings::fresh(s.led_t,now,SETTLE_US) || hot || stop || overload) {
            clear_since_ = clear_frame_ = -1;
        } else {
            if (clear_frame_ < epoch || !warnings::fresh(clear_frame_,now,SETTLE_US))
                clear_since_ = -1;
            if (clear_since_ < 0) clear_since_ = s.led_t;
            clear_frame_ = s.led_t;
            if (low_heat_ == LowHeat::WAIT_CLEAR && clear_frame_ - clear_since_ >= SETTLE_US)
                low_heat_ = LowHeat::RETRY;
        }
        if (low_heat_ == LowHeat::WAIT_CLEAR || low_heat_ == LowHeat::LOCKED ||
            (low_heat_ == LowHeat::RETRY && !readings_known)) {
            disarm();
            return 0;
        }
        const int owner_limit = owner_w < 0 ? continuous : owner_w;
        const int retry_limit = (owner_limit < continuous ? owner_limit : continuous) / 2;
        const int limit = ordinary_ceiling(continuous, limits.discharge_w, saved_w, s, now,
                                           hot, overload, stop, known, readings_known);
        return low_heat_ == LowHeat::RETRY && limit > retry_limit ? retry_limit : limit;
    }
private:
    int ordinary_ceiling(int continuous, int peak_w, int saved_w, const vebus::State &s,
                         int64_t now, bool hot, bool overload, bool stop, bool known, bool readings_known) {
        // Qualify once on the leading edge. The successful reduction itself
        // takes support below 80%; it must not trigger a second cut to zero.
        if (hot) {
            if (overload || hard_stop_ || !readings_known ||
                (!thermal_derating_ && -s.inverter_w.v <= continuous * 0.8)) stop = true;
        } else if (known) thermal_derating_ = false;
        if (stop || readings_known) hard_stop_ = stop;
        if (hard_stop_ || !readings_known) {
            disarm();
            if (overload || held_w_ >= 0) { held_w_ = 0; step_at_ = -1; }
            return warning_ceiling() < 0 ? continuous : warning_ceiling();
        }
        // Confirm the result of a commanded reduction even if the LED clears.
        if (step_at_ >= 0 && now - step_at_ >= SETTLE_US) {
            if (s.inverter_w.t <= step_at_ || s.led_t <= step_at_ ||
                -s.inverter_w.v > held_w_ + READBACK_TOLERANCE_W) held_w_ = 0;
            step_at_ = -1;
        }
        if (hot) {
            disarm();
            if (!thermal_derating_) {
                int target = continuous * 60 / 100;
                if (saved_w >= 0 && saved_w < target) target = saved_w;
                if (held_w_ >= 0 && held_w_ < target) target = held_w_;
                held_w_ = target;
                step_at_ = now;
                thermal_derating_ = true;
            } else if (step_at_ < 0 && -s.inverter_w.v > held_w_ + READBACK_TOLERANCE_W) {
                held_w_ = 0;
            }
            return held_w_;
        }
        if (overload) {
            disarm();
            if (step_at_ >= 0 || held_w_ == 0) return held_w_;
            const int ceiling_w = saved_w >= 0 && saved_w < continuous ? saved_w : continuous;
            return reduce(s.inverter_w.v, ceiling_w, now);
        }
        // Load alone can stay high after falling back because the grid takes
        // the excess. Re-arm only when both load and converter have headroom.
        if (s.acout_w.v <= continuous * 0.9f && fabsf(s.inverter_w.v) <= continuous * 0.9f) {
            if (low_since_ < 0) low_since_ = now;
            if (now - low_since_ >= GRID_RECOVERY_SECONDS * 1000000LL) {
                ready_ = true;
                peak_since_ = -1;
                held_w_ = -1;
            }
        } else low_since_ = -1;
        if (held_w_ >= 0) return held_w_;
        if (saved_w <= continuous) { disarm(); return continuous; }
        if (s.acout_w.v <= continuous) return continuous;
        if (ready_) { peak_since_ = now; ready_ = false; }
        if (peak_since_ < 0 || now - peak_since_ >= GRID_PEAK_SECONDS * 1000000LL) return continuous;
        // Only support real AC-out load. No overload allowance for grid export.
        return s.acout_w.v >= peak_w ? peak_w : int(s.acout_w.v);
    }
};
}
