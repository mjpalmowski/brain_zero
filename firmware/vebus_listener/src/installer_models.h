#pragma once
#ifdef BRAIN_ZERO_INSTALLER
#include <stdint.h>
class NimBLECharacteristic;
namespace installer_models {
constexpr uint8_t SELECT=32, PATCH=33, COMMIT=34, FETCH=35;
void command(const uint8_t *p,unsigned n,uint16_t client,unsigned mtu,uint32_t boot,NimBLECharacteristic &out);
void reset();
void counters(uint32_t &full,uint32_t &wire);
}
#endif
