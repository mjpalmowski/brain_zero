#pragma once
#include <stddef.h>
#include <stdint.h>
class Preferences;
namespace smartsolar {
struct Summary;
Summary summary();
bool set_scheduled(Preferences &store,bool on);
// All functions run on the Arduino loop, never on VE.Bus or the GAP task.
void begin(Preferences &store);
const char *configure(Preferences &store, unsigned slot, bool remove,
                      const char *address, const char *key);
void poll(bool paused);
unsigned enabled_mask();
size_t state_json(char *out, size_t cap, bool console=false);
} // namespace smartsolar
