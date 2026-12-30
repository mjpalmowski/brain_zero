#pragma once
#include <Arduino.h>

class Preferences;

// The password is mandatory: while none is stored nobody has access, and only setup may store one.
namespace console_auth {
enum class Access { NONE, SESSION, API };
void begin(Preferences &store);
bool enabled();
bool has_token();
bool throttled(uint32_t now);
bool check_password(const String &password, uint32_t now);
bool set_password(const String &password);
bool reset();  // physical serial console only: back to setup, with everything locked
bool rotate_token(char (&token)[65]);
Access access(const String &cookie, const String &authorization, uint32_t now);
String sign_in(uint32_t now);
// Only called after password verification. The second cookie is scoped to /login.
bool browser_login(const String &cookie, uint32_t now, bool remember, String &session, String &device);
String resume(const String &cookie, uint32_t now);
bool sign_out(const String &cookie, uint32_t now);
constexpr char FORGET[] = "bz_remember=; Path=/login; HttpOnly; SameSite=Strict; Max-Age=0";
}
