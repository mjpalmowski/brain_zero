#include "wifi_recovery.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace wifi_recovery;
    Policy policy;
    policy.observe_gateway(1);
    for (unsigned i = 0; i < 10; ++i) policy.probe(false);
    assert(!policy.due(60000, true)); // An ICMP-filtered LAN can still serve the Dashboard.
    policy.probe(true);
    uint32_t now = UINT32_MAX - RETRY_MS / 2;
    for (unsigned outage = 0; outage < 32; ++outage) {
        for (unsigned i = 0; i < MISSES - 1; ++i) policy.probe(false);
        assert(!policy.due(now, true));
        policy.probe(false);
        assert(policy.due(now, true));
        assert(policy.needs_radio_cycle() == (outage != 0));
        policy.cycled(now);
        policy.observe_gateway(0);
        assert(!policy.due(now + RETRY_MS - 1, false));
        assert(policy.due(now + RETRY_MS, false));
        policy.observe_gateway(1);
        assert(policy.confirmed());
        now += RETRY_MS;
    }
    policy.probe(true);
    assert(!policy.due(now, true));
    assert(!policy.due(now + STABLE_MS, true));
    assert(!policy.needs_radio_cycle());
    assert(!policy.due(now + STABLE_MS + RETRY_MS - 1, false));
    assert(policy.due(now + STABLE_MS + RETRY_MS, false));
    policy.observe_gateway(2);
    assert(!policy.confirmed());
    puts("32 repeated gateway failures, DHCP loss, ICMP filtering, stable link and timer wrap passed");
}
