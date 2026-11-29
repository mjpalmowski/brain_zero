#pragma once

#include <stdint.h>

namespace multiplus_ii {

struct Model {
    uint16_t product_id;  // first four decimal digits packed as BCD, as in Venus
    uint8_t nominal_voltage;
    const char *name;
    uint16_t continuous_w;  // AC output at 25 C, watts rather than VA
    uint8_t charger_a, transfer_a;
    uint16_t dc_min_cv, dc_max_cv;
    uint16_t ac_v;
    int charge_ceiling_w() const {
        const int watts = int(charger_a) * dc_max_cv / 100;
        // The 48/5000 installation requested a 3500 W limit. The classic
        // charger profiles were also qualified with that software ceiling.
        const bool limited = product_id == 0x2623 || product_id == 0x2626 ||
            product_id == 0x2698 || product_id == 0x2609 || product_id == 0x2614;
        return limited && watts > 3500 ? 3500 : watts;
    }
};

// Identity for 230 V monitoring, independent of runtime features and write access.
// Match Victron's VE.Bus firmware archive device metadata against its product specifications:
// https://updates.victronenergy.com/feeds/VEBus/firmware-archive/
// https://www.victronenergy.com/inverters-chargers/multiplus-ii
// Electrical ratings: Victron MultiPlus-II 230V and MultiPlus-II 4k/4k5/6k5
// technical specifications, section 7. A zero charger rating means unresolved.
// One prefix can cover several enclosures or firmware variants, including GX and EasySolar.
inline const Model *find(uint32_t firmware) {
    static constexpr Model models[] = {
        {0x2601, 48, "MultiPlus-II 48/4k5/55-32", 4000, 55, 32, 3800, 6000, 230},
        {0x2602, 48, "MultiPlus-II 48/6k5/100-50", 6000, 100, 50, 3800, 6000, 230},
        {0x2604, 12, "MultiPlus-II 12/5000/220-50", 4000, 220, 50, 950, 1700, 230},
        {0x2605, 12, "MultiPlus-II 12/3000/120-32", 2400, 120, 32, 950, 1700, 230},
        {0x2611, 24, "MultiPlus-II 24/3000/70-32", 2400, 70, 32, 1900, 3300, 230},
        {0x2615, 24, "MultiPlus-II 24/5000/120-50", 4000, 120, 50, 1900, 3300, 230},
        {0x2619, 48, "MultiPlus-II 48/15000/200-100", 12000, 200, 100, 3800, 6600, 230},
        {0x2621, 48, "MultiPlus-II 48/8000/110-100", 6400, 110, 100, 3800, 6600, 230},
        {0x2623, 48, "MultiPlus-II 48/5000/70-50", 4000, 70, 50, 3800, 6600, 230},
        {0x2625, 48, "MultiPlus-II 48/3000/35-32", 2400, 35, 32, 3800, 6600, 230},
        {0x2626, 48, "MultiPlus-II 48/5000/70-50", 4000, 70, 50, 3800, 6600, 230},
        {0x2627, 48, "MultiPlus-II 48/10000/140-100", 8000, 140, 100, 3800, 6600, 230},
        {0x2628, 48, "MultiPlus-II 48/3000/35-32", 2400, 35, 32, 3800, 6600, 230},
        {0x2629, 48, "MultiPlus-II 48/3000/35-32", 2400, 35, 32, 3800, 6600, 230},
        // The 2630 archive label says 180 A, while the current 12/4k manual says 160 A.
        {0x2630, 12, "MultiPlus-II 12/4k", 3400, 0, 32, 950, 1700, 230},
        {0x2636, 48, "MultiPlus-II 48/4k5 (low transformer ratio)", 4000, 0, 32, 3800, 6000, 230},
        {0x2637, 48, "MultiPlus-II 48/6k5 (low transformer ratio)", 6000, 0, 50, 3800, 6000, 230},
        {0x2682, 48, "MultiPlus-II 48/8000/110-100", 6400, 110, 100, 3800, 6600, 230},
        {0x2683, 48, "MultiPlus-II 48/10000/140-100", 8000, 140, 100, 3800, 6600, 230},
        {0x2684, 48, "MultiPlus-II 48/15000/200-100", 12000, 200, 100, 3800, 6600, 230},
        {0x2696, 24, "MultiPlus-II 24/5000/120-50", 4000, 120, 50, 1900, 3300, 230},
        {0x2697, 24, "MultiPlus-II 24/3000/70-32", 2400, 70, 32, 1900, 3300, 230},
        {0x2698, 48, "MultiPlus-II 48/5000/70-50", 4000, 70, 50, 3800, 6600, 230},
        {0x2699, 48, "MultiPlus-II 48/3000/35-32", 2400, 35, 32, 3800, 6600, 230},
    };

    const uint32_t prefix = firmware / 1000;
    if (prefix < 2600 || prefix > 2699) return nullptr;
    const uint16_t product_id = 0x2600 | ((prefix / 10 % 10) << 4) | (prefix % 10);
    for (const Model &model : models)
        if (model.product_id == product_id) return &model;
    return nullptr;
}

// These two older profiles have exact captured identities and charger descriptors.
// Keep them separate from the MultiPlus-II monitoring catalogue.
inline const Model *electrical_model(uint32_t firmware) {
    static constexpr Model classic12{0x2609, 12, "MultiPlus 12/3000/120-16", 2400, 120, 16, 950, 1700, 230};
    static constexpr Model classic24{0x2614, 24, "MultiPlus 24/5000/120-100", 4000, 120, 100, 1900, 3300, 230};
    if (firmware == 2609510) return &classic12;
    if (firmware == 2614492) return &classic24;
    return find(firmware);
}
}  // namespace multiplus_ii
