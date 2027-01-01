#pragma once
// Shuts the Hatch's other ports on a network that is not its home (networks.h: packet_shut). Main loop only.
#include "esphome/core/defines.h"
#ifdef USE_HATCH_WEB_NETWORKS
#include "networks.h"

namespace esphome::hatch_web::port_guard {
void home();                              // everything is reached, as on a Hatch with one network
void away(const networks::Ports &open);   // only these, over the Wi-Fi the Hatch has joined
}  // namespace esphome::hatch_web::port_guard
#endif
