#pragma once
#ifdef BRAIN_ZERO_INSTALLER
#include <Arduino.h>
#include <Preferences.h>

namespace installer_ble {
bool init_host();
void begin(Preferences &prefs,bool claimed);
bool open_window(String &reply);
void poll(bool owner_reachable);
void nearby_status(char *out, size_t size);
bool nearby_matches(const String &id);
bool decide_nearby(const String &request, bool approve);
bool selected();
void describe(char *out,size_t size);
bool forget();
bool add_phone();
bool can_invite();
bool phone_slots_full();
void close_invitation();
bool allocated();
}
#endif
