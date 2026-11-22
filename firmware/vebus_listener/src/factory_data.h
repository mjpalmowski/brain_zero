// What must outlive an erase, kept in two otherwise unused sectors of the "spiffs" partition.
//
// Sector 0: "erase everything" in progress, so a power cut cannot leave half of it behind (DLM-1).
// Sector 1: this unit's setup network, written when it is programmed. Until a console password
//           exists the station joins only that network, whose key only the owner has (AUM-5-2).
//           Layout, little-endian: "BZS1", ssid[33], password[65], serial[16], FNV-1a of those 118 bytes.
#pragma once

#include "device_settings.h"

namespace factory_data {
bool setup_network(device_settings::Network &out);  // false: this unit was not programmed with one
bool request_erase();                               // takes effect at the next start
void resume_erase();                                // first thing in setup(), before any Preferences
}
