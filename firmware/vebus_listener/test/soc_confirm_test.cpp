// Checks src/soc_confirm.h, and that the ESS policy stores nothing from a reading not yet confirmed.
#include <stdio.h>

#include "ess_policy.h"
#include "soc_confirm.h"

static int failures = 0;
#define CHECK(cond)                                        \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #cond); \
            failures++;                                    \
        }                                                  \
    } while (0)

static const int64_t S = 1000000;

static void startup() {
    ess::SocConfirm c;
    c.sample(80, 5 * S);
    CHECK(!c.settled() && c.value() == 80);
    c.sample(80, 5 * S);  // the same reading seen again by the next policy run
    CHECK(!c.settled());
    c.sample(80, 10 * S);
    CHECK(c.settled() && c.value() == 80);

    for (int wrong = 0; wrong < 3; wrong++) {
        ess::SocConfirm m;
        for (int i = 0; i < 3; i++) m.sample(i == wrong ? 0 : 50, (5 + 5 * i) * S);
        CHECK(m.settled() && m.value() == 50);
    }
}

static void changes() {
    ess::SocConfirm c;
    c.sample(50, 5 * S);
    c.sample(50, 10 * S);
    c.sample(0, 15 * S);
    CHECK(c.value() == 50);  // one
    c.sample(50, 20 * S);
    CHECK(c.value() == 50);
    c.sample(9, 25 * S);
    CHECK(c.value() == 50);
    c.sample(8.5f, 30 * S);
    CHECK(c.value() == 9);   // two: only as far as both agree
    c.sample(8.5f, 35 * S);
    CHECK(c.value() == 8.5f);
    c.sample(70, 35 * S + ess::SocConfirm::GAP_US + 1);
    CHECK(!c.settled() && c.value() == 70);
}

static void policy() {
    ess::Settings s;
    s.enabled = true;
    s.mode = ess::Mode::OPTIMIZED;
    s.min_soc = 10;
    ess::Inputs in;
    in.soc_valid = true;
    in.soc_settled = false;
    in.soc = 5;
    ess::Policy p;
    ess::Decision d = p.decide(s, in, 0);
    CHECK(d.flags & ess::FLAG_NO_FEED_IN);
    CHECK(p.memory.state == ess::SOC_GUARD_DEFAULT && !p.changed());
    in.soc_settled = true;
    p.decide(s, in, 0);
    CHECK(p.memory.state == ess::SOC_GUARD_LOW_SOC_CHARGE && p.changed());

    ess::Policy stopped;
    stopped.memory.state = ess::SOC_GUARD_DISCHARGED;
    in.soc_settled = false;
    in.soc = 90;
    d = stopped.decide(s, in, 0);
    CHECK((d.flags & ess::FLAG_NO_FEED_IN) && stopped.memory.state == ess::SOC_GUARD_DISCHARGED);
}

int main() {
    startup();
    changes();
    policy();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
