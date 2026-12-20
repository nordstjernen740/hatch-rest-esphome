// With "Resume After Power Cut" on, a power cut (the memory a restart keeps comes up empty, and what flash had not
// yet been handed is lost) brings back the light and the card sound that were on, by the copy in flash; with it off,
// nothing comes back, as before. The copy is written when something that matters changes, not every second.
#include "hatch_plus.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace esphome;
using namespace esphome::hatch_plus;
static bool near(float a, float b) { return std::fabs(a - b) < 0.0005f; }
static ResumeRecord note;  // stands in for the memory that survives a restart (not a power cut)
struct Rig {
  light::LightState light, clock;
  media_player::MediaPlayer player;
  select::Select stock;
  switch_::Switch repeat, show_clock, rainbow, power_cut;
  text::Text text;
  hatch_display::HatchDisplay display;
  HatchPlus controller;
  explicit Rig(bool resume_on, bool after_power_cut) {
    controller.set_light(&light); controller.set_media_player(&player);
    controller.set_stock_sound(&stock); controller.set_loop_switch(&repeat);
    controller.set_clock_switch(&show_clock); controller.set_clock_light(&clock);
    controller.set_text(&text); controller.set_display(&display); controller.set_rainbow_switch(&rainbow);
    repeat.state = true;
    repeat.on_control = [&](bool value) { player.make_call().set_command(value ? media_player::MEDIA_PLAYER_COMMAND_REPEAT_ONE : media_player::MEDIA_PLAYER_COMMAND_REPEAT_OFF).perform(); };
    power_cut.state = resume_on;  // a restored switch: its state is there before the controller starts
    controller.set_power_cut_switch(&power_cut);
    controller.set_resume_store(&note);
    controller.set_resume_uri([this]() { return player.playing ? player.uri : std::string(); });
    controller.set_orderly_restart(!after_power_cut);
    controller.add_button("touch", "next", "stop");
    controller.setup();
    controller.set_power_lost(after_power_cut);
  }
  void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) { clock_ms += 20; if (!player.queue.empty()) { player.tick(); if (player.stopping) player.finish_stop(); } controller.loop(); } }
  void sound(const std::string &uri, float volume) { player.volume = volume; player.make_call().set_media_url(uri).perform(); run(100); assert(player.playing && player.uri == uri); }
  void hold(const std::string &name, uint32_t ms) { controller.button_event(name, true); run(ms); controller.button_event(name, false); run(40); }
  void tap(const std::string &name) { controller.button_event(name, true); run(60); controller.button_event(name, false); run(40); }
};
// The power goes: the memory is gone and whatever flash had not been handed is lost.
static void power_cut() {
  std::memset(&note, 0, sizeof(note));
  preferences.pending.clear();
  clock_ms += 10000;
}
static bool copy_on_disk(ResumeRecord *out = nullptr) {
  const auto found = preferences.disk.find(POWER_CUT_STORAGE_KEY);
  if (found == preferences.disk.end() || found->second.size() != sizeof(ResumeRecord)) return false;
  ResumeRecord r;
  std::memcpy(&r, found->second.data(), sizeof(r));
  if (out != nullptr) *out = r;
  return valid_resume(r);
}
int main() {
  const std::string ocean = "hatch-library:///Sleep_Sounds/Crashing_Ocean_Waves_20210412.wav";
  const std::string brahms = "hatch-library:///Rest_Sounds/wav/011_brahms16.wav";
  // ---- Switched off: as before, a power cut brings nothing back, and nothing is written for it. ----
  preferences = Preferences{}; clock_ms = 5000; std::memset(&note, 0, sizeof(note));
  {
    Rig r(false, false);
    r.run(7000);
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(3000);
    assert(valid_resume(note));
    assert(preferences.disk.find(POWER_CUT_STORAGE_KEY) == preferences.disk.end());
  }
  power_cut();
  {
    Rig r(false, true);
    r.run(9000);
    assert(r.light.calls == 0 && !r.player.playing);
  }
  // ---- Switched on. ----
  preferences = Preferences{}; clock_ms = 5000; std::memset(&note, 0, sizeof(note));
  {
    Rig r(true, false);
    r.run(7000);
    // Bedtime: red at 5 %, the ocean at 30 %, looping. The copy is in flash within the second.
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(1500);
    ResumeRecord c{};
    assert(copy_on_disk(&c) && c.playing == 1 && std::string(c.uri) == ocean && near(c.volume, 0.3f) && c.attempts == 0);
    // Every second the note is taken again; the copy is not written again for nothing.
    const int writes = preferences.writes;
    r.run(20000);
    assert(preferences.writes == writes);
    // A volume step: not at once (it waits for the few minutes), then once.
    r.player.volume = 0.35f; r.run(3000);
    assert(copy_on_disk(&c) && near(c.volume, 0.3f));
    r.run(5u * 60000u);
    r.controller.on_shutdown();  // stands in for ESPHome's own write of what waits
    assert(copy_on_disk(&c) && near(c.volume, 0.35f));
    // Another sound: at once.
    r.sound(brahms, 0.35f);
    r.run(1500);
    assert(copy_on_disk(&c) && std::string(c.uri) == brahms);
  }
  // A power cut. After the usual delay the light and the sound come back from flash; the try is counted there at once.
  power_cut();
  {
    Rig r(true, true);
    r.player.volume = 0.35f;
    r.run(5000);
    assert(r.light.calls == 0 && !r.player.playing);
    r.run(1200);
    assert(r.light.calls == 1 && r.light.remote_values.on && r.light.remote_values.red == 1.0f && near(r.light.remote_values.brightness, 0.05f));
    ResumeRecord c{};
    assert(copy_on_disk(&c) && c.attempts == 1);
    r.run(2000);
    assert(r.player.playing && r.player.uri == brahms && r.player.repeat);
    // It held for a minute: the count goes back to 0, in flash too.
    r.run(62000);
    assert(copy_on_disk(&c) && c.attempts == 0 && c.playing == 1);
  }
  // Two power cuts in a row, each inside the first minute after going back: the third start leaves it be, and the
  // copy then says "nothing on".
  power_cut();
  { Rig r(true, true); r.run(9000); assert(r.player.playing); }
  power_cut();
  { Rig r(true, true); r.run(9000); assert(r.player.playing); ResumeRecord c{}; assert(copy_on_disk(&c) && c.attempts == 2); }
  power_cut();
  {
    Rig r(true, true);
    r.run(9000);
    assert(r.light.calls == 0 && !r.player.playing);
    r.run(2000);
    assert(!copy_on_disk());
  }
  // Someone is quicker: a tap before the decision, and what was on is not brought back over it.
  preferences = Preferences{}; clock_ms = 5000; std::memset(&note, 0, sizeof(note));
  {
    Rig r(true, false);
    r.run(7000);
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(1500);
    assert(copy_on_disk());
  }
  power_cut();
  {
    Rig r(true, true);
    r.run(2000);
    r.hold("touch", 1000);  // held: everything off
    r.run(8000);
    assert(!r.player.playing);
    assert(!copy_on_disk());  // and that off is what the copy says now
  }
  // An off while it runs clears the copy: after the next power cut nothing comes back.
  preferences = Preferences{}; clock_ms = 5000; std::memset(&note, 0, sizeof(note));
  {
    Rig r(true, false);
    r.run(7000);
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(1500);
    assert(copy_on_disk());
    r.hold("touch", 1000);
    r.light.remote_values.on = false;
    r.run(2000);
    assert(!r.player.playing && !copy_on_disk());
  }
  power_cut();
  { Rig r(true, true); r.run(9000); assert(r.light.calls == 0 && !r.player.playing); }
  // Switched off later: the copy says "nothing on" at once, so switching on again weeks later brings back nothing old.
  preferences = Preferences{}; clock_ms = 5000; std::memset(&note, 0, sizeof(note));
  {
    Rig r(true, false);
    r.run(7000);
    r.light.remote_values = {true, 1, 0, 0, 0, 0.05f, 1};
    r.sound(ocean, 0.3f);
    r.run(1500);
    assert(copy_on_disk());
    r.power_cut.state = false;
    r.run(1500);
    assert(!copy_on_disk());
  }
  std::puts("power cut ok");
  return 0;
}
