#pragma once
#ifdef BRAIN_ZERO_INSTALLER
#include <stdint.h>
class NimBLECharacteristic;
namespace installer_files {
constexpr uint8_t FIRST=16, LAST=23, PACKET=182;
void command(const uint8_t *data, unsigned count, uint16_t connection, unsigned mtu,
             NimBLECharacteristic &reply, const uint8_t (&phone)[7]);
void expire();
void reset();
bool applying();
bool transferring();
}
#endif
