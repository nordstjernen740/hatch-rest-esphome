#pragma once
// The Wi-Fi networks a Hatch keeps, and when it looks for them. Nothing of the Hatch is touched here (tested on a
// host: tests/host/hatch_web/networks_test.cpp); hatch_web_networks.cpp does what is decided.
//
// A Hatch keeps up to MAX networks. The first is its home Wi-Fi. That one stays where a Hatch always kept its one
// network (ESPHome's own record, hatch_web_kept.h: ESPHOME_WIFI_KEY), so a Hatch that is updated has its home by
// itself and a firmware from before this still finds it. The others are in a record of their own (Extras), which
// older firmware does not know. A Hatch with no others is left to ESPHome's Wi-Fi exactly as before.
//
// Home is not like the others: on any other network there may be strangers (access.h: Where::away). So home is never
// taken off or replaced by adding a network, only by naming another one home.
#include <cstdint>
#include <cstring>
#include <string_view>

namespace esphome::hatch_web::networks {

constexpr int MAX = 5, EXTRA = MAX - 1;   // home and four more

struct Network {
  char ssid[33]{};
  char password[65]{};
  uint8_t tried{0};   // 1: it has been joined with this password
  std::string_view name() const { return ssid; }
};
struct Extras {
  uint8_t version{1};
  uint8_t count{0};
  uint8_t spare[2]{};
  Network list[EXTRA]{};
};

enum class Change : uint8_t { DONE, FULL, IS_HOME, NOT_KEPT, IN_USE };
constexpr const char *text(Change c) {
  switch (c) {
    case Change::DONE: return "";
    case Change::FULL: return "The Hatch keeps five networks. Remove one first";
    case Change::IS_HOME: return "That is the home Wi-Fi";
    case Change::NOT_KEPT: return "The Hatch does not keep that network";
    case Change::IN_USE: return "The Hatch is on that network now";
  }
  return "";
}

class List {
 public:
  // What was kept. A record that is not whole counts as none; home named again among the others, and a name that is
  // there twice, are left out.
  void load(std::string_view home, std::string_view password, const Extras *kept) {
    *this = List{};
    put_(home_, home, password, 1);
    if (kept == nullptr || kept->version != 1 || kept->count > EXTRA) return;
    for (int i = 0; i < kept->count; i++) {
      const Network &n = kept->list[i];
      if (std::memchr(n.ssid, 0, sizeof(n.ssid)) == nullptr || std::memchr(n.password, 0, sizeof(n.password)) == nullptr) { extras_ = Extras{}; return; }
      if (n.ssid[0] == 0 || n.name() == home_.name() || find_(n.name()) >= 0) continue;
      extras_.list[extras_.count++] = n;
    }
  }
  const Network &home() const { return home_; }
  const Extras &extras() const { return extras_; }
  bool has_home() const { return home_.ssid[0] != 0; }
  // Others are only used beside a home: a Hatch without one is a new Hatch, whatever else is still written down.
  bool several() const { return has_home() && extras_.count > 0; }
  int count() const { return has_home() ? 1 + extras_.count : 0; }
  // 0 is home.
  const Network &at(int i) const { return i == 0 ? home_ : extras_.list[i - 1]; }
  bool keeps(std::string_view ssid) const { return !ssid.empty() && ((has_home() && ssid == home_.name()) || find_(ssid) >= 0); }
  bool is_home(std::string_view ssid) const { return has_home() && ssid == home_.name(); }

  // Another network, or another password for one that is kept.
  Change add(std::string_view ssid, std::string_view password, bool tried) {
    if (is_home(ssid)) return Change::IS_HOME;
    int i = find_(ssid);
    if (i < 0) {
      if (extras_.count >= EXTRA) return Change::FULL;
      i = extras_.count++;
    }
    put_(extras_.list[i], ssid, password, tried ? 1 : 0);
    return Change::DONE;
  }
  Change may_add(std::string_view ssid) const {
    return is_home(ssid) ? Change::IS_HOME : find_(ssid) < 0 && extras_.count >= EXTRA ? Change::FULL : Change::DONE;
  }
  Change remove(std::string_view ssid) {
    if (is_home(ssid)) return Change::IS_HOME;
    const int i = find_(ssid);
    if (i < 0) return Change::NOT_KEPT;
    for (int k = i; k + 1 < extras_.count; k++) extras_.list[k] = extras_.list[k + 1];
    extras_.list[--extras_.count] = Network{};
    return Change::DONE;
  }
  // The one named becomes home, and what was home takes its place among the others.
  Change make_home(std::string_view ssid) {
    if (is_home(ssid)) return Change::DONE;
    const int i = find_(ssid);
    if (i < 0) return Change::NOT_KEPT;
    const Network was = home_;
    home_ = extras_.list[i];
    extras_.list[i] = was;
    return Change::DONE;
  }
  void home_password(std::string_view password) { const Network was = home_; put_(home_, was.name(), password, 1); }
  // It has been joined. True when that is news (and worth writing down).
  bool joined(std::string_view ssid) {
    const int i = find_(ssid);
    if (i < 0 || extras_.list[i].tried) return false;
    extras_.list[i].tried = 1;
    return true;
  }
  // ESPHome's Wi-Fi tries what it sees by this first and by strength second: home, then the strongest.
  static constexpr int8_t priority(int i) { return i == 0 ? 1 : 0; }

 protected:
  int find_(std::string_view ssid) const {
    for (int i = 0; i < extras_.count; i++)
      if (ssid == extras_.list[i].name()) return i;
    return -1;
  }
  static void put_(Network &n, std::string_view ssid, std::string_view password, uint8_t tried) {
    n = Network{};
    std::memcpy(n.ssid, ssid.data(), ssid.size() < sizeof(n.ssid) ? ssid.size() : sizeof(n.ssid) - 1);
    std::memcpy(n.password, password.data(), password.size() < sizeof(n.password) ? password.size() : sizeof(n.password) - 1);
    n.tried = tried;
  }
  Network home_{};
  Extras extras_{};
};

// Whether the radio's reason for a join that failed is the password (ESP-IDF's wifi_err_reason_t: MIC_FAILURE,
// 4WAY_HANDSHAKE_TIMEOUT, AUTH_FAIL, HANDSHAKE_TIMEOUT).
constexpr bool password_reason(int reason) { return reason == 14 || reason == 15 || reason == 202 || reason == 204; }
constexpr int WRONG_AFTER = 3;   // so many times in a row: one alone also happens on a weak signal

// ---- looking for the kept networks while the Hatch's own network is open ----
// ESPHome's Wi-Fi looks without a pause while it finds nothing, and every one of its looks throws a phone off the
// Hatch's own network. So while a phone is on it (or has just been invited by two presses of the bottom button) the
// search is taken from ESPHome, and the Hatch looks itself: one short look every half minute, which a phone stays
// through. Joining a network closes the Hatch's own, so that waits for a moment when nobody uses the page.
//
//   FREE     ESPHome has the networks and looks for them
//   HELD     ESPHome has none, so it does nothing; the short looks are made instead
//   TRYING   ESPHome has one network, just given by a phone: it is kept once it has been joined
//
// A Hatch that keeps one network is only held after the two presses, so that a second can be given to it.
constexpr uint32_t SETTLE_MS = 600;            // what ESPHome's Wi-Fi had begun has been called off and said so
constexpr uint32_t INVITED_MS = 2 * 60000;     // for the phone to join after the presses, or to come back
constexpr uint32_t QUIET_MS = 60000;           // nothing asked for so long: nobody uses the page
constexpr uint32_t USE_MAX_MS = 30 * 60000;    // a page left open does not keep the Hatch from home for ever
constexpr uint32_t LOOK_MS = 30000, FIRST_LOOK_MS = 4000;
constexpr uint32_t BLIND_MS = 10 * 60000;      // a network that hides its name is not seen by a look: tried anyway
constexpr uint32_t TURN_MS = 60000;            // what ESPHome gets once it has the search back
constexpr uint32_t TRY_MS = 75000;             // as a new Hatch's first network

enum class Act : uint8_t { NOTHING, HOLD, RELEASE, LOOK, TRY, TRIED, NOT_JOINED };

struct Facts {
  bool connected{false};
  bool own_open{false};      // the Hatch's own network is open
  bool several{false};
  bool window{false};        // the bottom button's window (access.h)
  int phones{0};             // on the Hatch's own network
  int wrong{0};              // TRYING: times in a row the password was refused
};

class Search {
 public:
  enum class State : uint8_t { FREE, HELD, TRYING };
  State state() const { return state_; }
  bool held() const { return state_ == State::HELD; }
  bool trying() const { return state_ == State::TRYING || want_try_; }
  // The bottom button was pressed twice.
  void invite(uint32_t now) { invited_ = true; invited_at_ = now; turn_ = false; }
  // A request came over the Hatch's own network.
  void request(uint32_t now) {
    if (!used_ || now - used_at_ >= QUIET_MS) use_began_ = now;
    used_ = true;
    used_at_ = now;
  }
  // One of the short looks has ended. `kept`: it saw a network the Hatch keeps.
  void looked(bool kept) { sees_ = kept; }
  // A network was given over the Hatch's own: try it from `at` on (the phone gets its answer first).
  void want_try(uint32_t at) { want_try_ = true; try_at_ = at; }
  // The list is another one: while ESPHome is looking, it has to begin again with it.
  void changed() { again_ = state_ == State::FREE; }

  Act tick(uint32_t now, const Facts &f) {
    if (state_ == State::TRYING) {
      if (f.connected) { state_ = State::FREE; turn_ = again_ = false; return Act::TRIED; }
      if (f.wrong < WRONG_AFTER && now - since_ < TRY_MS) return Act::NOTHING;
      invite(now);   // the phone comes back to read what became of it
      hold_(now);
      return Act::NOT_JOINED;
    }
    if (f.connected) {
      // (Joined meanwhile, and the Hatch's own network has closed: what was given there goes with it.)
      const bool was = held();
      state_ = State::FREE;
      want_try_ = invited_ = used_ = turn_ = again_ = false;
      return was ? Act::RELEASE : Act::NOTHING;
    }
    if (invited_ && now - invited_at_ >= INVITED_MS) invited_ = false;
    if (used_ && now - used_at_ >= QUIET_MS) used_ = false;
    if (turn_ && now - turn_at_ >= TURN_MS) turn_ = false;
    const bool wanted = f.own_open && (f.several || f.window) && (f.phones > 0 || invited_);
    const bool try_now = want_try_ && static_cast<int32_t>(now - try_at_) >= 0;
    if (state_ == State::FREE) {
      if (!try_now && !again_ && (!wanted || turn_)) return Act::NOTHING;
      hold_(now);
      return Act::HOLD;
    }
    if (now - since_ < SETTLE_MS) return Act::NOTHING;
    if (try_now) {
      want_try_ = false;
      state_ = State::TRYING;
      since_ = now;
      return Act::TRY;
    }
    if (want_try_) return Act::NOTHING;
    const bool busy = invited_ || (used_ && now - use_began_ < USE_MAX_MS);
    if (again_ || !wanted || (!busy && (sees_ || now - since_ >= BLIND_MS))) {
      state_ = State::FREE;
      again_ = false;
      turn_ = true;
      turn_at_ = now;
      return Act::RELEASE;
    }
    if (static_cast<int32_t>(now - look_at_) < 0) return Act::NOTHING;
    look_at_ = now + LOOK_MS;
    return Act::LOOK;
  }

 protected:
  void hold_(uint32_t now) {
    state_ = State::HELD;
    since_ = now;
    look_at_ = now + FIRST_LOOK_MS;
    sees_ = false;
  }
  State state_{State::FREE};
  bool invited_{false}, used_{false}, turn_{false}, sees_{false}, want_try_{false}, again_{false};
  uint32_t since_{0}, invited_at_{0}, used_at_{0}, use_began_{0}, turn_at_{0}, look_at_{0}, try_at_{0};
};

// ---- what an away network may reach ----
// Besides the page, a Hatch answers on ports that take whoever is on the network for one of its household: ESPHome's
// API (a Hatch no Home Assistant has given a key yet takes one from anybody), ESPHome's updates, and Sendspin (any
// server may play). On a network that is not home they are shut where packets come in (port_guard.cpp): of the TCP
// ports a program could listen on, the page's is open, the API's and Sendspin's are while the bottom button's window
// is, the API's only with a key, and no other ever is. Ports from OWN_PORTS up are the near ends of the Hatch's own
// connections (lwIP's range), which go on.
constexpr uint16_t OWN_PORTS = 0xC000;
struct Ports {
  uint16_t page{80}, api{0}, music{0};   // 0: shut
};
constexpr bool port_shut(const Ports &open, uint16_t port) {
  return port < OWN_PORTS && (port == 0 || (port != open.page && port != open.api && port != open.music));
}
// The IPv4 packet at `p`, of which `size` bytes are in one piece: is it to be dropped?
constexpr bool packet_shut(const Ports &open, const uint8_t *p, unsigned size) {
  if (size < 20 || (p[0] >> 4) != 4) return false;   // not one: lwIP's to refuse
  if (p[9] != 6) return false;                       // not TCP
  if (((p[6] & 0x1F) << 8 | p[7]) != 0) return false;   // a later piece of one: useless without its first
  const unsigned header = (p[0] & 0x0F) * 4u;
  if (header < 20 || size < header + 4) return true;
  return port_shut(open, static_cast<uint16_t>(p[header + 2] << 8 | p[header + 3]));
}

}  // namespace esphome::hatch_web::networks
