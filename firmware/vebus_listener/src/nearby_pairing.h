#pragma once
#include <stdint.h>

namespace nearby_pairing {
enum class Phase { Idle, Requested, Passkey, Bonded, Approved };

// Owned by a single GAP connection generation. Radio callbacks and the owner
// web handler synchronize access with the installer's existing peer lock.
struct Request {
    Phase phase = Phase::Idle;
    uint32_t epoch = 0, id = 0, number = 0, until = 0;
    uint8_t platform = 0;

    bool active(uint32_t generation, uint32_t now) const {
        return phase != Phase::Idle && epoch == generation && int32_t(until - now) > 0;
    }
    bool pinEntry = false;
    bool awaitingOwner() const { return phase == Phase::Passkey || phase == Phase::Bonded; }
    bool showingPin() const { return pinEntry && phase == Phase::Approved; }
    bool start(uint32_t generation, uint32_t now, uint32_t ticket, uint8_t os) {
        if (!ticket || (os != 1 && os != 2) || active(generation, now)) return false;
        phase = Phase::Requested; epoch = generation; id = ticket; platform = os;
        number = 0; pinEntry = false; until = now + 60000;
        return true;
    }
    bool challenge(uint32_t generation, uint32_t now, uint32_t code, bool bonded) {
        if (!active(generation, now) || phase != Phase::Requested || code > 999999) return false;
        pinEntry = !bonded; phase = bonded ? Phase::Bonded : Phase::Passkey; number = code;
        until = now + 60000;
        return true;
    }
    bool approve(uint32_t generation, uint32_t now, uint32_t ticket) {
        if (!active(generation, now) || !awaitingOwner() || id != ticket) return false;
        phase = Phase::Approved; until = now + (pinEntry ? 60000 : 25000);
        return true;
    }
};
}
