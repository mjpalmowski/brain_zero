// Channels, power and 20 MHz width, applied whenever the radio starts.
#pragma once

namespace radio_guard {
bool setup_network(const char *ssid, const char *password);
bool holds();         // station mode, 20 MHz and no more than the allowed power, as the driver reports them
unsigned link_mhz();  // the width negotiated with the access point, 0 = not joined or unknown
}  // namespace radio_guard
