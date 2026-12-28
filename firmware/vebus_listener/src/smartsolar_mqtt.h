#pragma once
#include <stddef.h>
namespace ha { struct Settings; struct Ids; }
namespace smartsolar {
int entity_count();
bool discovery(int index, unsigned mask, const ha::Settings &cfg, const ha::Ids &ids,
               char *topic, size_t tcap, char *payload, size_t cap);
} // namespace smartsolar
