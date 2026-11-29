#pragma once

#include "vebus_state.h"
#include <math.h>

namespace ess {

// Return the available real-power budget at the active RMS current limit. A
// non-unity power factor consumes some of the available VA. Only the verified
// single-phase, single-input path has all the measurements used here.
struct AcBudget { int feeder_w, charging_import_w; };
inline AcBudget ac_budget(const vebus::State &s, int64_t now, int64_t epoch, bool grid_accepted, int charge_input_da = -1) {
    auto fresh = [&](int64_t t) {
        return t >= 0 && t >= epoch && now >= t && now - t < 2000000;
    };
    const auto &ac = s.ac_monitor;
    const auto &phase = ac.phases[0];
    if (!grid_accepted || !s.bus_fresh(now) || ac.phase_count != 1 || ac.input_count != 1 ||
        ac.last_input != 1 || !fresh(ac.input_t) || !fresh(phase.t) || !phase.mains_a_known ||
        phase.device_state < 7 || phase.device_state > 9 || !fresh(s.limit_a.t) ||
        !fresh(s.limit_max_a.t) || !fresh(s.acin_w.t) || !fresh(s.acout_w.t)) return {-1, -1};

    const auto *model = s.electrical_model(now);
    if (!model || !model->transfer_a || model->ac_v != 230) return {-1, -1};
    const float volts = phase.mains_v, amps = fabsf(phase.mains_a);
    const float limit = s.limit_a.v, max_limit = s.limit_max_a.v;
    if (!(volts >= 187 && volts <= 265 && amps <= 200 && limit >= 0 &&
          limit <= max_limit && max_limit <= 100) || !isfinite(s.acin_w.v)) return {-1, -1};
    const float apparent = volts * amps, real = fabsf(s.acin_w.v);
    // Different telegrams need not be simultaneous. Reject a materially
    // inconsistent pair instead of treating an unknown power factor as unity.
    if (real > apparent + fmaxf(100, apparent * 0.05f)) return {-1, -1};
    const float non_active_sq = fmaxf(0, apparent * apparent - real * real);
    auto real_w = [&](float limit_a) {
        const float rated_va = volts * limit_a;
        if (non_active_sq == 0) return int(rated_va);
        return int(sqrtf(fmaxf(0, rated_va * rated_va - non_active_sq)));
    };
    const float feeder_a = fminf(limit, model->transfer_a);
    const int feeder_w = real_w(feeder_a);
    if (charge_input_da < 0 || charge_input_da >= feeder_a * 10) return {feeder_w, feeder_w};
    return {feeder_w, real_w(charge_input_da / 10.0f)};
}

} // namespace ess
