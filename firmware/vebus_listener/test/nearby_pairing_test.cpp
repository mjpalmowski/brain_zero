#include "../src/nearby_pairing.h"
#include <cassert>
#include <cstdint>

using nearby_pairing::Request;

int main() {
    Request request;
    assert(!request.start(8, 100, 11, 0));
    assert(request.start(8, 100, 11, 2));
    assert(!request.approve(8, 101, 11));
    assert(!request.start(8, 102, 12, 1));
    assert(!request.challenge(9, 103, 18, false));
    assert(request.challenge(8, 104, 18, false));
    assert(!request.challenge(8, 105, 19, true));
    assert(!request.approve(8, 106, 12));
    assert(!request.approve(9, 106, 11));
    assert(!request.approve(8, 28104, 11));
    assert(request.start(9, 28105, 15, 1));
    assert(request.challenge(9, 28106, 60, true));
    assert(request.approve(9, 28107, 15));
    assert(!request.approve(9, 28108, 15));
    assert(!request.active(9, 53107));

    // millis() wraps while the installer compares the number.
    request = {};
    assert(request.start(10, UINT32_MAX - 900, 19, 1));
    assert(request.challenge(10, UINT32_MAX - 800, 0, false));
    assert(request.approve(10, 100, 19));
    assert(request.active(10, 25099));
    assert(!request.active(10, 25100));
}
