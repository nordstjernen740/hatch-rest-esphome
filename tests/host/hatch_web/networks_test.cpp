// The Wi-Fi networks a Hatch keeps (esphome/components/hatch_web/networks.h): the list, the search while a phone is
// on the Hatch's own network, and what an away network may reach. Driven by tests/test_hatch_web.py.
#include "networks.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace esphome::hatch_web::networks;

static void lists() {
  List l;
  // A Hatch updated from a firmware with one network: that one is home, and there is nothing else to do.
  l.load("Home", "example-only", nullptr);
  assert(l.has_home() && !l.several() && l.count() == 1 && l.at(0).name() == "Home" && std::string(l.home().password) == "example-only");
  // Adding never touches home, up to four more.
  assert(l.add("Home", "other-password", false) == Change::IS_HOME && std::string(l.home().password) == "example-only");
  for (const char *n : {"A", "B", "C", "D"}) assert(l.may_add(n) == Change::DONE && l.add(n, "password-" + std::string(n), false) == Change::DONE);
  assert(l.count() == MAX && l.several() && l.may_add("E") == Change::FULL && l.add("E", "", false) == Change::FULL && l.count() == MAX);
  // One that is kept takes a new password, also when the list is full, and is untried again.
  assert(l.joined("B") && !l.joined("B") && !l.joined("nobody") && !l.joined("Home"));
  assert(l.may_add("B") == Change::DONE && l.add("B", "new-password", false) == Change::DONE && l.count() == MAX);
  assert(l.at(2).name() == "B" && l.at(2).tried == 0 && std::string(l.at(2).password) == "new-password");
  // What is written down comes back.
  List again;
  const Extras kept = l.extras();
  again.load("Home", "example-only", &kept);
  assert(again.count() == MAX && again.at(4).name() == "D" && again.keeps("C") && !again.keeps("") && !again.keeps("E"));
  // Home is not removed; the others are, with their password.
  assert(l.remove("Home") == Change::IS_HOME && l.remove("E") == Change::NOT_KEPT && l.remove("A") == Change::DONE);
  assert(l.count() == 4 && l.at(1).name() == "B" && l.extras().list[3].password[0] == 0 && l.extras().list[3].ssid[0] == 0);
  // Another home: the old one stays in the list, tried as it was.
  assert(l.make_home("E") == Change::NOT_KEPT && l.make_home("C") == Change::DONE && l.is_home("C") && l.keeps("Home") && l.count() == 4);
  assert(l.at(2).name() == "Home" && std::string(l.at(2).password) == "example-only" && l.at(2).tried == 1);
  assert(l.make_home("C") == Change::DONE && l.is_home("C"));
  l.home_password("changed-at-the-router");
  assert(l.is_home("C") && std::string(l.home().password) == "changed-at-the-router");
  // Home first, the others alike (the stronger of them is ESPHome's to choose).
  static_assert(List::priority(0) > List::priority(1) && List::priority(1) == List::priority(4));

  // Records that are not whole, from a later version, or that name home or one network twice.
  Extras bad = kept;
  bad.version = 2;
  again.load("Home", "x", &bad);
  assert(again.count() == 1);
  bad = kept; bad.count = 5;
  again.load("Home", "x", &bad);
  assert(again.count() == 1);
  bad = kept; std::memset(bad.list[1].ssid, 'x', sizeof(bad.list[1].ssid));
  again.load("Home", "x", &bad);
  assert(again.count() == 1);
  bad = kept; std::memset(bad.list[1].password, 'x', sizeof(bad.list[1].password));
  again.load("Home", "x", &bad);
  assert(again.count() == 1);
  again.load("C", "x", &kept);   // an older firmware was given C as its one network meanwhile
  assert(again.count() == 4 && again.is_home("C"));
  bad = kept; bad.list[3] = bad.list[0];
  again.load("Home", "x", &bad);
  assert(again.count() == 4);
  // No home: a new Hatch, whatever else is there.
  again.load("", "", &kept);
  assert(!again.has_home() && !again.several() && again.count() == 0 && !again.is_home(""));
  // The longest there can be.
  const std::string name(32, 'n'), pass(63, 'p');
  List longest;
  longest.load(name, pass, nullptr);
  assert(longest.home().name() == name && longest.home().password == pass && longest.add(name + "x", "", false) == Change::DONE);
  static_assert(sizeof(Extras) == 400);   // as written down: a Hatch that is updated must read it
  for (const Change c : {Change::FULL, Change::IS_HOME, Change::NOT_KEPT, Change::IN_USE}) assert(text(c)[0] != 0);
  assert(text(Change::DONE)[0] == 0);
}

// A Hatch in time: a second a step, and what it was told to do.
struct Run {
  Search s;
  Facts f;
  uint32_t now;
  int looks{0}, holds{0}, releases{0};
  explicit Run(uint32_t start) : now(start) { f.own_open = true; }
  Act step(uint32_t ms = 1000) {
    now += ms;
    const Act a = s.tick(now, f);
    looks += a == Act::LOOK; holds += a == Act::HOLD; releases += a == Act::RELEASE;
    return a;
  }
  // Until something other than a look is asked for; -1 when nothing was for `seconds`.
  int until(Act want, int seconds) {
    for (int i = 1; i <= seconds; i++) {
      const Act a = step();
      if (a == want) return i;
      if (a != Act::NOTHING && a != Act::LOOK) return -2;
    }
    return -1;
  }
};

static void search(uint32_t start) {
  {  // One network: the search is ESPHome's, a phone on the Hatch's own network or not. Exactly as it was.
    Run r(start);
    r.f.phones = 1;
    for (int i = 0; i < 7200; i++) { r.s.request(r.now); assert(r.step() == Act::NOTHING); }
  }
  {  // ... but for the two presses, after which a second can be given to it; once the window has shut it is ESPHome's again.
    Run r(start);
    r.s.invite(r.now); r.f.window = true;
    assert(r.step() == Act::HOLD && r.s.held());
    r.f.phones = 1;
    for (int i = 0; i < 300; i++) { r.s.request(r.now); const Act a = r.step(); assert(a == Act::NOTHING || a == Act::LOOK); }
    assert(r.looks >= 9);
    r.f.window = false;
    assert(r.until(Act::RELEASE, 2) > 0 && r.until(Act::HOLD, 600) == -1);
  }
  {  // Several, and nobody on the Hatch's own network: ESPHome looks without a pause.
    Run r(start);
    r.f.several = true;
    assert(r.until(Act::HOLD, 3600) == -1 && r.looks == 0);
    // A phone joins: it is not thrown off again, and the Hatch goes on looking.
    r.f.phones = 1;
    assert(r.step() == Act::HOLD);
    for (int i = 0; i < 500; i++) assert(r.step() != Act::RELEASE);
    assert(r.looks >= 16 && r.holds == 1);
    // A look sees a network it keeps, and nobody uses the page: it joins.
    r.s.looked(true);
    assert(r.step() == Act::RELEASE && !r.s.held());
    // It could not join after all: ESPHome gets a minute before the phone's turn comes again.
    const int again = r.until(Act::HOLD, 120);
    assert(again >= 59 && again <= 61);
  }
  {  // While somebody uses the page the Hatch stays, seen or not...
    Run r(start);
    r.f.several = true; r.f.phones = 1;
    assert(r.step() == Act::HOLD);
    for (int i = 0; i < 1200; i++) { r.s.request(r.now); r.s.looked(true); assert(r.step() != Act::RELEASE); }
    // ...until a minute after the last thing asked.
    r.s.looked(true);
    const int quiet = r.until(Act::RELEASE, 120);
    assert(quiet >= 58 && quiet <= 61);
  }
  {  // A page left open does not keep it from home for ever.
    Run r(start);
    r.f.several = true; r.f.phones = 1;
    r.step();
    int i = 0;
    for (; i < 7200; i++) { r.s.request(r.now); r.s.looked(true); if (r.step() == Act::RELEASE) break; }
    assert(i >= 1790 && i <= 1810);
  }
  {  // A home that hides its name is not seen by a look: it is tried all the same, every ten minutes.
    Run r(start);
    r.f.several = true; r.f.phones = 1;
    r.step();
    const int blind = r.until(Act::RELEASE, 1200);
    assert(blind >= 599 && blind <= 601);
  }
  {  // The phone leaves: ESPHome has the search back.
    Run r(start);
    r.f.several = true; r.f.phones = 1;
    r.step();
    r.f.phones = 0;
    assert(r.until(Act::RELEASE, 3) > 0);
  }
  {  // Given over the Hatch's own network: answered, tried alone, joined.
    Run r(start);
    r.s.invite(r.now); r.f.window = true; r.f.phones = 1;
    r.step(); r.step();
    r.s.want_try(r.now + 750);
    assert(r.s.trying() && r.step(500) == Act::NOTHING && r.step(500) == Act::TRY && r.s.trying() && !r.s.held());
    for (int i = 0; i < 20; i++) assert(r.step() == Act::NOTHING);
    r.f.connected = true; r.f.own_open = false;
    assert(r.step() == Act::TRIED && !r.s.trying() && r.step() == Act::NOTHING);
    // Lost later: ESPHome looks at once.
    r.f.connected = false;
    assert(r.step() == Act::NOTHING && r.s.state() == Search::State::FREE);
  }
  {  // The search was ESPHome's when it was given: it is taken first, and what ESPHome had begun gets time to end.
    Run r(start);
    r.s.want_try(r.now);
    assert(r.step(16) == Act::HOLD && r.step(16) == Act::NOTHING && r.step(SETTLE_MS) == Act::TRY);
  }
  {  // Not there: given up after a minute and a quarter, and the phone finds the Hatch's own network again.
    Run r(start);
    r.f.several = true;
    r.s.want_try(r.now);
    r.step(); r.step();
    assert(r.s.trying());
    const int gone = r.until(Act::NOT_JOINED, 100);
    assert(gone == 75 && r.s.held() && !r.s.trying());
    const int back = r.until(Act::RELEASE, 300);
    assert(back >= 119 && back <= 121);   // (no phone came back)
  }
  {  // A wrong password is known sooner: the third time.
    Run r(start);
    r.s.want_try(r.now);
    r.step(); r.step();
    r.f.wrong = WRONG_AFTER - 1;
    assert(r.step() == Act::NOTHING);
    r.f.wrong = WRONG_AFTER;
    assert(r.step() == Act::NOT_JOINED && r.s.held());
    // One network kept, its window still open: the next try can be made.
    r.f.wrong = 0; r.f.window = true;
    r.s.want_try(r.now);
    assert(r.step() == Act::TRY);
  }
  {  // The list changed while ESPHome was looking: it begins again with the new one.
    Run r(start);
    r.f.several = true;
    r.s.changed();
    assert(r.step() == Act::HOLD && r.step() == Act::RELEASE && r.until(Act::HOLD, 600) == -1);
  }
  {  // Taken off its networks and joined all the same: ESPHome has to have them back.
    Run r(start);
    r.f.several = true; r.f.phones = 1;
    assert(r.step() == Act::HOLD);
    r.f.connected = true;
    assert(r.step() == Act::RELEASE && r.step() == Act::NOTHING);
  }
}

static void ports() {
  constexpr Ports shut{80, 0, 0}, pressed{80, 6053, 8928};
  static_assert(!port_shut(shut, 80) && port_shut(shut, 6053) && port_shut(shut, 3232) && port_shut(shut, 8928) && port_shut(shut, 0) && port_shut(shut, 49151));
  static_assert(!port_shut(pressed, 6053) && !port_shut(pressed, 8928) && port_shut(pressed, 3232) && port_shut(pressed, 0));
  static_assert(!port_shut(shut, OWN_PORTS) && !port_shut(shut, 65535));   // answers to what the Hatch asked itself
  const auto packet = [](int protocol, int port, int words = 5, int fragment = 0) {
    std::string p(60, '\0');
    p[0] = static_cast<char>(0x40 | words);
    p[6] = static_cast<char>(fragment >> 8); p[7] = static_cast<char>(fragment & 255);
    p[9] = static_cast<char>(protocol);
    p[words * 4 + 2] = static_cast<char>(port >> 8); p[words * 4 + 3] = static_cast<char>(port & 255);
    return p;
  };
  const auto dropped = [&](const std::string &p, size_t size = 60) { return packet_shut(shut, reinterpret_cast<const uint8_t *>(p.data()), static_cast<unsigned>(size)); };
  assert(dropped(packet(6, 3232)) && dropped(packet(6, 6053)) && !dropped(packet(6, 80)) && !dropped(packet(6, 50000)));
  assert(dropped(packet(6, 3232, 8)) && !dropped(packet(6, 80, 8)));          // with options in its header
  assert(!dropped(packet(17, 5353)) && !dropped(packet(17, 68)) && !dropped(packet(1, 0)));   // names, addresses, ping
  assert(dropped(packet(6, 3232, 5, 0x2000)) && !dropped(packet(6, 3232, 5, 0x0010)));       // the first piece of several; a later one
  assert(dropped(packet(6, 80), 22) && dropped(packet(6, 80, 3)) && !dropped(packet(6, 80), 10));   // cut short before the port
}

int main() {
  lists();
  search(1000);
  search(0xFFFFFFFFu - 100000u);   // over the clock's wrap (49 days)
  ports();
  for (const int reason : {14, 15, 202, 204}) assert(password_reason(reason));
  for (const int reason : {1, 2, 8, 200, 201, 203, 205}) assert(!password_reason(reason));
  std::printf("networks ok\n");
  return 0;
}
