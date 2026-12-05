#pragma once
#ifdef BRAIN_ZERO_INSTALLER
#include <stdint.h>
class NimBLECharacteristic;
namespace installer_image {
constexpr uint8_t DATA=49, FINISH=50, CANCEL=51;
const char *start(uint32_t id,uint32_t size,const char *proof);
void command(const uint8_t *,unsigned,uint16_t,unsigned,NimBLECharacteristic &);
void reset();
void expire();
}
#endif
