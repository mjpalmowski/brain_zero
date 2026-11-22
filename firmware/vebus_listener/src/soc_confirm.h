// The state of charge as the ESS policy may act on it. The bus checksum passes about one in twenty
// two-bit errors, so one reading alone must not change what is stored: a level counts as crossed only
// when the two latest readings are both beyond it. Plain C++, tested by test/soc_confirm_test.cpp.
#pragma once

#include <stdint.h>

namespace ess {

class SocConfirm {
  public:
    static constexpr int64_t GAP_US = 60000000;  // after this long without a reading, start again

    // A reading and the time it was received; repeating the same time changes nothing.
    void sample(float soc, int64_t t) {
        if (count_ && t == last_t_) return;
        if (!count_ || t < last_t_ || t - last_t_ > GAP_US) {
            settled_ = false;
            count_ = 0;
        }
        last_t_ = t;
        if (settled_) {
            const float low = previous_ < soc ? previous_ : soc, high = previous_ < soc ? soc : previous_;
            value_ = value_ < low ? low : value_ > high ? high : value_;
            previous_ = soc;
            return;
        }
        seen_[count_++] = soc;
        previous_ = soc;
        value_ = soc;  // provisional
        if (count_ == 2 && seen_[0] == seen_[1]) {
            settled_ = true;
        } else if (count_ == 3) {
            value_ = median(seen_[0], seen_[1], seen_[2]);
            settled_ = true;
        }
    }

    // Until settled() this is just the latest reading: usable to hold back, not to store anything.
    float value() const { return value_; }
    bool settled() const { return settled_; }

  private:
    static float median(float a, float b, float c) {
        const float low = a < b ? a : b, high = a < b ? b : a;
        return c < low ? low : c > high ? high : c;
    }
    float seen_[3] = {}, value_ = 0, previous_ = 0;
    int64_t last_t_ = 0;
    uint8_t count_ = 0;
    bool settled_ = false;
};

}  // namespace ess
