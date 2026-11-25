// Readback only. A seen wire value is not itself proof of coil polarity.
#include "inverter_controls.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

int main() {
    using namespace vebus;
    Decoder d;
    uint8_t number = 0;
    auto feed = [&](bool multi, int64_t t, std::initializer_list<uint8_t> payload) {
        uint8_t wire[64];
        const size_t n = build_frame(multi ? 0x83 : 0x80, multi ? 0x83 : 0x80, 0xFE, number++,
                                     payload.begin(), payload.size(), wire, sizeof wire);
        d.feed(wire, n, t, !multi);
    };
    auto raw = [&](int64_t t) { return d.state().aux_relay_raw(t); };
    feed(true, 1, {0,192,0x85,1,0,0,0});
    assert(raw(1) == -1);
    feed(false, 2, {0,192,0x30,12,0});
    feed(true, 3, {0,192,0x85,1,0,0,0});
    assert(raw(3) == 1);
    assert(raw(5000003) == -1);
    feed(false, 4, {0,193,0x30,0,12});
    feed(true, 5, {0,193,0x85,42,0,0,0});
    assert(raw(5) == 0);
    feed(false, 6, {0,193,0x30,0,12});
    feed(true, 7, {0,193,0x85,42,0});
    assert(raw(7) == -1);
    feed(false, 8, {0,193,0x30,12,0});
    feed(true, 9, {0,193,0x85,255,255,0,0});
    assert(raw(9) == 65535 && !d.state().aux_relay_state(9));
    feed(false, 10, {0,193,0x30,12,0});
    feed(true, 11, {0,193,0x90});
    assert(raw(11) == -1);
    feed(false, 12, {0,193,0x05});
    feed(true, 13, {0,193,0x82,0x4b,0x08,0x28,0,8,0x1d});
    feed(false, 14, {0,193,0x36,12,0});
    feed(true, 15, {0,193,0x8e,6,0,0,0x80});
    assert(d.state().aux_relay_bit(15) == 5);
    auto read_word = [&](int t, uint8_t low) {
        feed(false, t, {0,193,0x30,12,0});
        feed(true, t+1, {0,193,0x85,low,0xcd,0,0});
        return d.state().aux_relay_state(t+1);
    };
    assert(!strcmp(read_word(16,0x40),"De-energised"));
    assert(!strcmp(read_word(18,0x50),"De-energised"));
    assert(!strcmp(read_word(20,0x60),"Energised"));
    assert(!d.state().aux_relay_state(15000040));
    feed(false, 22, {0,193,0x36,12,0});
    feed(true, 23, {0,193,0x8e,5,0,0,0x80});
    assert(!read_word(24,0x60));
    feed(false, 26, {0,193,0x36,12,0});
    feed(true, 27, {0,193,0x8e,6,0,0,0});
    assert(d.state().aux_relay_bit(27) == -1 && !read_word(28,0x60));
    assert(!inverter::command_key("aux_relay"));
}
