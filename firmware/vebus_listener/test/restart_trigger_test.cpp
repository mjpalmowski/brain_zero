#include "restart_trigger.h"
#include <assert.h>
#include <string.h>
using namespace restart_trigger;

int main() {
    Record r{};
    const uint64_t at = (1ULL << 32) + 2000;
    for (unsigned id = 1; id <= unsigned(Cause::MAINTENANCE_DOWNLOAD); ++id) {
        const auto cause = static_cast<Cause>(id);
        assert(label(cause) && *label(cause));
        for (unsigned other = 1; other < id; ++other) assert(strcmp(label(cause), label(static_cast<Cause>(other))));
        remember(r, cause, 17, at);
        assert(take(r, true, 17, at + 900000) == cause);
        assert(take(r, true, 17, at + 900001) == Cause::NONE);
    }
    remember(r, Cause::INSTALL, 17, at);
    assert(take(r, true, 16, at + 1) == Cause::NONE);
    remember(r, Cause::WIFI_GATEWAY, 17, at);
    assert(take(r, false, 17, at + 1) == Cause::NONE);
    assert(take(r, true, 17, at + 2) == Cause::NONE);
    remember(r, Cause::FORGET_WIFI, 17, at);
    r.rtc_us++;
    assert(take(r, true, 17, at + 2) == Cause::NONE);
    remember(r, Cause::ROLLBACK, 17, at);
    assert(take(r, true, 17, at + 61000000) == Cause::NONE);
    remember(r, Cause::CONSOLE, 17, at);
    assert(take(r, true, 17, at - 1) == Cause::NONE);
    remember(r, static_cast<Cause>(255), 17, at);
    assert(take(r, true, 17, at) == Cause::NONE);
}
