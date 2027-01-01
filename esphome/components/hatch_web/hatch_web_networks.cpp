// The Hatch's own web page on the device: the Wi-Fi networks it keeps beside its home Wi-Fi, as networks.h decides
// it, done to ESPHome's Wi-Fi, the settings store and the other ports.
//
// ESPHome's Wi-Fi does the looking and the joining. It is made for one network given at run time, but takes several
// through init_sta() and add_sta(), and of those it sees it tries the one with the highest priority first and the
// stronger of two alike. Its list is only changed while it is joined (it does not use it then) or after the search
// was taken from it (networks.h: HELD): changed under a look that is running, it would try the new networks in the
// order of the list instead of by what it sees.
#include "hatch_web.h"
#ifdef USE_HATCH_WEB_NETWORKS

#include "port_guard.h"
#include "wifi_scan.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/log.h"
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#include <esp_event.h>
#include <esp_wifi.h>
#include <cstring>
#include <mutex>

namespace esphome::hatch_web {
static const char *const TAG = "hatch_web";
static constexpr uint16_t SENDSPIN_PORT = 8928;   // the Sendspin protocol's own, for a player that is called

// How often in a row a network refused its password. Counted on ESP-IDF's event task, read by the main loop.
namespace {
struct Refused {
  char ssid[33]{};
  uint8_t times{0};
};
std::mutex refused_mutex;
Refused refused[networks::MAX + 1];
int refused_next = 0;

void on_disconnected(void *, esp_event_base_t, int32_t, void *data) {
  const auto *event = static_cast<const wifi_event_sta_disconnected_t *>(data);
  if (event == nullptr || !networks::password_reason(event->reason)) return;
  char ssid[33]{};
  std::memcpy(ssid, event->ssid, event->ssid_len < 32 ? event->ssid_len : 32);
  std::lock_guard lock(refused_mutex);
  for (auto &r : refused) {
    if (std::strcmp(r.ssid, ssid) != 0) continue;
    if (r.times < 255) r.times++;
    return;
  }
  Refused &r = refused[refused_next];
  refused_next = (refused_next + 1) % (networks::MAX + 1);
  std::memcpy(r.ssid, ssid, sizeof(ssid));
  r.times = 1;
}
int refused_times(const char *ssid) {
  std::lock_guard lock(refused_mutex);
  for (const auto &r : refused)
    if (r.ssid[0] != 0 && std::strcmp(r.ssid, ssid) == 0) return r.times;
  return 0;
}
void forget_refused(const char *ssid) {
  std::lock_guard lock(refused_mutex);
  for (auto &r : refused)
    if (std::strcmp(r.ssid, ssid) == 0) r = Refused{};
}
wifi::WiFiAP station(const networks::Network &n, int8_t priority) {
  wifi::WiFiAP ap{};
  ap.set_ssid(static_cast<const char *>(n.ssid));
  ap.set_password(static_cast<const char *>(n.password));
  ap.set_priority(priority);
  return ap;
}
}  // namespace

void HatchWeb::networks_load_() {
  wifi::SavedWifiSettings home{};
  networks::Extras extras{};
  const bool has_home = global_preferences->make_preference<wifi::SavedWifiSettings>(ESPHOME_WIFI_KEY, true).load(&home);
  const bool has_extras = global_preferences->make_preference<networks::Extras>(NETWORKS_KEY, true).load(&extras);
  home.ssid[sizeof(home.ssid) - 1] = 0;
  home.password[sizeof(home.password) - 1] = 0;
  this->nets_.load(has_home ? home.ssid : "", has_home ? home.password : "", has_extras ? &extras : nullptr);
}
// Generated set-up code calls this before anything is set up: a Hatch that keeps several networks gives ESPHome's
// Wi-Fi all of them before its first look. With one, ESPHome finds it by itself, as always. (Given networks at its
// start, ESPHome keeps what it is told to save under another key. Nothing is: save_wifi_sta() is for the first
// network of a Hatch without one.)
void HatchWeb::networks_early(wifi::WiFiComponent *wifi) {
  this->networks_load_();
  TravelKept travel{};
  if (global_preferences->make_preference<TravelKept>(TRAVEL_KEY).load(&travel) && travel.version == 1 && travel.on == 1) return;
  if (wifi == nullptr || !this->nets_.several()) return;
  port_guard::away({});   // until it is known to be at home
  this->networks_give_(wifi);
}
void HatchWeb::networks_give_(wifi::WiFiComponent *wifi) {
  wifi->clear_sta();
  wifi->init_sta(this->nets_.count());
  for (int i = 0; i < this->nets_.count(); i++) wifi->add_sta(station(this->nets_.at(i), networks::List::priority(i)));
}
// The others first: a power cut between the two then never costs the home Wi-Fi.
bool HatchWeb::networks_save_(bool home_too) {
  if (this->start_over_at_ != 0) return false;   // everything was just forgotten: nothing of it is written again
  bool ok = global_preferences->make_preference<networks::Extras>(NETWORKS_KEY, true).save(&this->nets_.extras());
  if (home_too) {
    wifi::SavedWifiSettings home{};
    std::memcpy(home.ssid, this->nets_.home().ssid, sizeof(this->nets_.home().ssid));
    std::memcpy(home.password, this->nets_.home().password, sizeof(this->nets_.home().password));
    ok = ok && global_preferences->make_preference<wifi::SavedWifiSettings>(ESPHOME_WIFI_KEY, true).save(&home);
#ifdef USE_HATCH_WEB_TRAVEL
    this->home_ssid_ = this->nets_.home().ssid;   // what travel mode looks for
#endif
  }
  ok = global_preferences->sync() && ok;
  if (!ok) ESP_LOGW(TAG, "The list of networks could not be kept");
  return ok;
}
bool HatchWeb::networks_off_() const {
#ifdef USE_HATCH_WEB_TRAVEL
  return this->travel_.on();   // the radio is travel mode's
#else
  return false;
#endif
}
bool HatchWeb::away() {
  return !this->joined_.empty() && this->nets_.has_home() && !this->nets_.is_home(this->joined_);
}
// Every pass of the main loop, whatever else of the page is off: which network the Hatch is on, and what may be
// reached there. Before any request is answered.
void HatchWeb::networks_watch_() {
  auto *wifi = wifi::global_wifi_component;
  if (wifi == nullptr) return;
  const bool connected = wifi->is_connected();
  // Asked again twice a second: a change of network that fell between two passes is seen too.
  if (connected && (this->joined_.empty() || millis() - this->joined_at_ >= 500)) {
    this->joined_at_ = millis();
    char ssid[wifi::SSID_BUFFER_SIZE];
    const std::string was = this->joined_;
    this->joined_ = wifi->wifi_ssid_to(ssid);
    if (!this->joined_.empty() && this->joined_ != was) {
      forget_refused(this->joined_.c_str());
      // The button's window was opened for the Hatch's own network; it goes along only to a network that was given there.
      if (this->search_.state() != networks::Search::State::TRYING) this->window_.close();
      if (this->nets_.joined(this->joined_)) this->networks_save_(false);
      if (this->away()) ESP_LOGI(TAG, "On a network that is not the home Wi-Fi: its updates and its other ports are shut");
    }
  } else if (!connected) {
    this->joined_.clear();
  }
  // At home, and on a Hatch that keeps one network, every port is as it always was.
  const bool home = connected && this->nets_.is_home(this->joined_);
  if (home || (!this->nets_.several() && !this->search_.trying() && !this->away())) {
    port_guard::home();
  } else {
    networks::Ports open{};
    open.page = this->base_->get_port();
    if (this->window_.is_open(millis())) {
      open.music = SENDSPIN_PORT;
#if defined(USE_API) && defined(USE_API_NOISE)
      // Without a key of its own it would take one from anybody.
      if (api::global_api_server != nullptr && api::global_api_server->get_noise_ctx().has_psk()) open.api = api::global_api_server->get_port();
#endif
    }
    port_guard::away(open);
  }
  // A list that changed while the Hatch is joined is for ESPHome's next search.
  if (this->nets_give_ && connected && !wifi->is_roaming() && !this->networks_off_()) {
    this->nets_give_ = false;
    this->networks_give_(wifi);
  }
}
// The search while the Hatch's own network is open (networks.h: Search).
void HatchWeb::networks_search_() {
  auto *wifi = wifi::global_wifi_component;
  if (wifi == nullptr || wifi->is_disabled() || this->radio_taken_ || this->networks_off_() || this->join_pending_ || !this->nets_.has_home()) return;
  if (this->looking_()) return;   // (ESPHome could not begin its own look beside it)
  if (!this->refused_listening_)
    this->refused_listening_ = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &on_disconnected, nullptr, nullptr) == ESP_OK;
  const uint32_t now = millis();
  networks::Facts facts{};
  facts.connected = wifi->is_connected();
  facts.own_open = wifi->is_ap_active();
  facts.several = this->nets_.several();
  facts.window = this->window_.is_open(now);
  if (!facts.connected && facts.own_open) {
    wifi_sta_list_t phones{};
    if (esp_wifi_ap_get_sta_list(&phones) == ESP_OK) facts.phones = phones.num;
  }
  if (this->search_.trying()) facts.wrong = refused_times(this->candidate_.ssid);
  const auto take = [wifi]() {
    wifi->clear_sta();
    esp_wifi_scan_stop();
    esp_wifi_disconnect();
  };
  switch (this->search_.tick(now, facts)) {
    case networks::Act::NOTHING: break;
    case networks::Act::HOLD:
      ESP_LOGD(TAG, "The Hatch's own network is in use: the search waits");
      take();
      break;
    case networks::Act::RELEASE:
      this->nets_give_ = false;
      this->networks_give_(wifi);
      if (!facts.connected) wifi->start_scanning();
      break;
    case networks::Act::LOOK: {
      // After a row of failed joins ESPHome has switched the joining half of the radio off: a look needs it.
      wifi_mode_t mode = WIFI_MODE_NULL;
      if (esp_wifi_get_mode(&mode) == ESP_OK && mode == WIFI_MODE_AP) esp_wifi_set_mode(WIFI_MODE_APSTA);
      this->look_();
      break;
    }
    case networks::Act::TRY:
      forget_refused(this->candidate_.ssid);
      wifi->set_sta(station(this->candidate_, 0));
      wifi->start_scanning();
      break;
    case networks::Act::TRIED: {
      if (this->nets_.is_home(this->candidate_.name())) {
        this->nets_.home_password(this->candidate_.password);
        this->networks_save_(true);
      } else if (this->nets_.add(this->candidate_.name(), this->candidate_.password, true) == networks::Change::DONE) {
        this->networks_save_(false);
      }
      this->nets_give_ = true;
      this->candidate_ = networks::Network{};
      ESP_LOGI(TAG, "The network given on the Hatch's page was joined, and is kept");
      // Its address there, for the phone that gave it.
      this->show_address();
      break;
    }
    case networks::Act::NOT_JOINED:
      take();
      this->join_failed_ = this->candidate_.ssid;
      this->join_wrong_ = facts.wrong > 0;
      this->candidate_ = networks::Network{};
      ESP_LOGW(TAG, "The network given on the Hatch's page could not be joined: not kept");
      break;
  }
}
std::vector<NetKept> HatchWeb::networks() {
  std::vector<NetKept> out;
  for (int i = 0; i < this->nets_.count(); i++) {
    const auto &n = this->nets_.at(i);
    out.push_back(NetKept{n.ssid, i == 0, this->joined_ == n.ssid, n.tried != 0, this->joined_ != n.ssid && refused_times(n.ssid) >= networks::WRONG_AFTER});
  }
  return out;
}
// Another list: kept, and given to ESPHome's Wi-Fi when that can take it.
std::string HatchWeb::networks_changed_(networks::Change change, bool home_too) {
  if (change != networks::Change::DONE) return networks::text(change);
  if (!this->networks_save_(home_too)) {
    this->networks_load_();
    return "The Hatch could not save that";
  }
  if (this->joined_.empty()) this->search_.changed();
  else this->nets_give_ = true;
  return "";
}
std::string HatchWeb::network_add(const std::string &ssid, const std::string &password, bool try_now) {
  if (!this->nets_.has_home()) return "Give the Hatch its home Wi-Fi first";
  if (this->search_.trying()) return "The Hatch is already switching networks";
  if (try_now && !this->networks_off_()) {
    // (Over the Hatch's own network the home Wi-Fi can be given too: its password may be another one now.)
    const auto may = this->nets_.may_add(ssid);
    if (may == networks::Change::FULL) return networks::text(may);
    if (!this->joined_.empty()) return "The Hatch is already switching networks";
    this->candidate_ = networks::Network{};
    std::memcpy(this->candidate_.ssid, ssid.data(), std::min(ssid.size(), sizeof(this->candidate_.ssid) - 1));
    std::memcpy(this->candidate_.password, password.data(), std::min(password.size(), sizeof(this->candidate_.password) - 1));
    this->join_failed_.clear();
    this->join_wrong_ = false;
    this->search_.want_try(millis() + 750u);   // its phone gets the answer first
    return "";
  }
  if (ssid == this->joined_) return networks::text(networks::Change::IN_USE);
  const auto change = this->nets_.add(ssid, password, false);
  if (change == networks::Change::DONE) forget_refused(ssid.c_str());
  return this->networks_changed_(change, false);
}
std::string HatchWeb::network_remove(const std::string &ssid) {
  if (!ssid.empty() && ssid == this->joined_ && !this->nets_.is_home(ssid)) return networks::text(networks::Change::IN_USE);
  return this->networks_changed_(this->nets_.remove(ssid), false);
}
std::string HatchWeb::network_home(const std::string &ssid) { return this->networks_changed_(this->nets_.make_home(ssid), true); }
std::string HatchWeb::joining() { return this->search_.trying() ? this->candidate_.ssid : ""; }
}  // namespace esphome::hatch_web
#endif  // USE_HATCH_WEB_NETWORKS
