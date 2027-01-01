#include "port_guard.h"
#ifdef USE_HATCH_WEB_NETWORKS
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <atomic>

namespace esphome::hatch_web::port_guard {
// Written by the main loop, read by the network's task with every packet.
static std::atomic<bool> shut{false};
static std::atomic<uint16_t> page{80}, api{0}, music{0};

void home() { shut.store(false); }
void away(const networks::Ports &open) {
  page.store(open.page);
  api.store(open.api);
  music.store(open.music);
  shut.store(true);
}
}  // namespace esphome::hatch_web::port_guard

// Every IPv4 packet passes here on its way into lwIP (the linker puts this before its ip4_input: __init__.py).
extern "C" err_t __real_ip4_input(struct pbuf *p, struct netif *inp);
extern "C" err_t __wrap_ip4_input(struct pbuf *p, struct netif *inp) {
  using namespace esphome::hatch_web;
  // ("st": ESP-IDF's name for the interface of the Wi-Fi that was joined; the Hatch's own network is "ap".)
  if (port_guard::shut.load(std::memory_order_relaxed) && inp != nullptr && inp->name[0] == 's' && inp->name[1] == 't') {
    const networks::Ports open{port_guard::page.load(std::memory_order_relaxed), port_guard::api.load(std::memory_order_relaxed),
                               port_guard::music.load(std::memory_order_relaxed)};
    if (networks::packet_shut(open, static_cast<const uint8_t *>(p->payload), p->len)) {
      pbuf_free(p);
      return ERR_OK;
    }
  }
  return __real_ip4_input(p, inp);
}
#endif
