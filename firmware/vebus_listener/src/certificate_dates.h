// The precompiled SDK verifies a certificate's chain and name but not its dates.
#pragma once

#include <stdint.h>

namespace certificate_dates {
struct Moment {
    int year, month, day, hour, minute, second;
};
inline int64_t order(const Moment &m) {
    return ((((int64_t(m.year) * 13 + m.month) * 32 + m.day) * 24 + m.hour) * 60 + m.minute) * 61 + m.second;
}
inline bool current(const Moment &from, const Moment &to, const Moment &now) {
    return order(from) <= order(now) && order(now) <= order(to);
}
}
