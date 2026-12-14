// Desktop exercise of the plugin against Tessera's plugin_api.h and LVGL.
// Only the display host and service transport are simulated.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "child_dosimeter.h"
#include <cassert>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <iostream>
#include <vector>

namespace {
using namespace esphome::child_dosimeter;
using namespace std;
using namespace tessera;
uint32_t now = epoch_of("2026-12-13T12:00:00Z");
Point finger;
JsonDocument payload, words, sent;
JsonDocument query;
uint32_t queries = 0;
string service;
int calls = 0;
bool accept = true;
function<Tile *()> make_tile;
function<Card *()> make_card;
unique_ptr<Tile> tile;
unique_ptr<Card> card;
lv_obj_t *area;
int w = 440, h = 380;
vector<uint32_t> pixels(480 * 480);

void flush(lv_display_t *d, const lv_area_t *, uint8_t *) { lv_display_flush_ready(d); }

void snapshot(const char *name) {
  lv_refr_now(nullptr);
  ofstream out(string(".check/") + name + ".raw", ios::binary);
  out.write(reinterpret_cast<const char *>(pixels.data()), pixels.size()*4);
}

lv_obj_t *find_label(lv_obj_t *obj, const string &str) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(obj, &lv_label_class) && str == lv_label_get_text(obj)) return obj;
  for (uint32_t i=0; i<lv_obj_get_child_count(obj); ++i)
    if (auto *found=find_label(lv_obj_get_child(obj, i), str)) return found;
  return nullptr;
}

bool has(const string &s) { return find_label(area, s) != nullptr; }
bool starts_with_label(lv_obj_t *obj, const string &prefix) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(obj, &lv_label_class) && string(lv_label_get_text(obj)).find(prefix) == 0) return true;
  for (uint32_t i=0; i<lv_obj_get_child_count(obj); ++i)
    if (starts_with_label(lv_obj_get_child(obj,i),prefix)) return true;
  return false;
}
bool shows(const string &drug) { return starts_with_label(area, drug); }

void reply(ChildDosimeter &plugin, JsonObjectConst data, uint32_t id=0) {
  JsonDocument answer;
  answer["re"] = id ? id : queries;
  answer["ok"] = !data.isNull();
  answer["result"] = data;
  plugin.on_message(answer.as<JsonObjectConst>());
  if (card) card->on_tick(now);
  else tile->on_tick(now);
}
void tap(const string &s) {
  lv_obj_update_layout(area);
  auto *label = find_label(area, s);
  if (!label) { cerr << "Missing button: " << s << endl; abort(); }
  auto *obj = lv_obj_get_parent(label);
  finger = {lv_obj_get_x(obj) + lv_obj_get_width(obj)/2, lv_obj_get_y(obj) + lv_obj_get_height(obj)/2};
  card->on_tap();
}

void load_tile() {
  card.reset();
  tile.reset();
  lv_obj_clean(area);
  lv_obj_set_size(area, w, h);
  tile.reset(make_tile());
  tile->create({area, w, h, 2, 2, "", "sensor.primary", 0, payload["o"]["plugin"].as<JsonObjectConst>(), true});
  tile->on_state(payload["x"].as<JsonObjectConst>());
  tile->on_tick(now);
}

void open_row(bool second=false) {
  load_tile();
  finger = {10, second ? h-1 : 1};
  tile->on_tap();
  assert(card);
}
}  // namespace

namespace tessera {
Plugin::Plugin() = default;
void Plugin::add_tile(const char *, function<Tile *()> make) { make_tile = make; }
void Plugin::add_card(const char *, function<Card *()> make, bool) { make_card = make; }
const char *Plugin::text(const char *key) const {
  auto value = words["screen"][key].as<const char *>();
  if (!value) { cerr << "Untranslated " << key << endl; abort(); }
  return value;
}
bool open_card(const char *, const char *, const string &entity, int index, const string &) {
  lv_obj_clean(area);
  card.reset(make_card());
  card->open({area,w,h,entity.c_str(),index});
  card->on_state(payload["x"].as<JsonObjectConst>());
  card->on_tick(now);
  return true;
}
bool action(const char *name, const string &entity, JsonVariantConst data) {
  assert(entity.empty());
  ++calls;
  service = name;
  sent.set(data);
  return accept;
}
uint32_t send(const Plugin *, JsonObjectConst request) {
  assert(request["ask"]=="call_service:script.child_dosimeter_lookup");
  assert(request["data"]["source"]=="sensor.primary");
  query.set(request);
  return ++queries;
}
uint32_t epoch() { return now; }
Point tap_point() { return finger; }
LocalTime local_time(uint32_t t) {
  time_t stamp = t;
  auto d = *gmtime(&stamp);
  return {d.tm_year+1900, d.tm_mon+1, d.tm_mday, d.tm_hour, d.tm_min, d.tm_sec, d.tm_wday+1};
}
string stamp_text(uint32_t t, const char *pattern) {
  time_t stamp = t;
  char buf[40];
  strftime(buf, sizeof(buf), pattern, gmtime(&stamp));
  return buf;
}
string clock_text(uint32_t t) { return stamp_text(t, "%H:%M"); }
string date_text(uint32_t t) { return stamp_text(t, "%d %b %Y"); }
namespace ui {
const lv_font_t *font(Font f) {
  if (!large()) return f==Font::BODY ? &lv_font_montserrat_12 : &lv_font_montserrat_14;
  if (f==Font::TITLE) return &lv_font_montserrat_22;
  return f==Font::BODY ? &lv_font_montserrat_16 : &lv_font_montserrat_18;
}
int text_width(const string &s, Font f) {
  lv_point_t size;
  lv_text_get_size(&size, s.c_str(), font(f), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}
lv_color_t paint(Tone t, theme::Role normal) {
  switch(t) {
    case Tone::ACCENT: return theme::color(theme::ACCENT);
    case Tone::BUSY: return lv_color_hex(theme::foreground(theme::ha::AMBER));
    case Tone::ALERT: return lv_color_hex(theme::foreground(theme::ha::RED));
    case Tone::GOOD: return lv_color_hex(theme::foreground(theme::ha::GREEN));
    default: return theme::color(normal);
  }
}
void set_tone(lv_obj_t *l, Tone t, theme::Role normal) { lv_obj_set_style_text_color(l, paint(t,normal),0); }
void set_fill(lv_obj_t *o, Tone t, theme::Role normal) { lv_obj_set_style_bg_color(o,paint(t,normal),0); }
void set_text(lv_obj_t *l, const string &s) { lv_label_set_text(l, s.c_str()); }
void set_font(lv_obj_t *l, Font f) { lv_obj_set_style_text_font(l,font(f),0); }
void marquee(lv_obj_t *l, bool on) { lv_label_set_long_mode(l,on ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT); }
lv_obj_t *label(lv_obj_t *p, Font f, theme::Role r) {
  auto *l = lv_label_create(p);
  set_font(l,f);
  set_tone(l,Tone::NORMAL,r);
  return l;
}
lv_obj_t *block(lv_obj_t *p, theme::Role r) {
  auto *o=lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_style_radius(o,12,0);
  lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
  set_fill(o,Tone::NORMAL,r);
  return o;
}
void takes_taps(lv_obj_t *) {}
}  // namespace ui
}  // namespace tessera

int main() {
  ifstream fixture(".check/message.json"), english("translations/en.json");
  assert(!deserializeJson(payload,fixture));
  assert(!deserializeJson(words,english));
  assert(epoch_of("2024-02-29T07:02:01.123456+01:00")==epoch_of("2024-02-29T06:02:01Z"));
  assert(!epoch_of("2023-02-29T10:00:00Z"));
  assert(age_months("2020-12-14", {2026,12,13})==71);
  assert(age_months("2020-12-14", {2026,12,14})==72);
  auto options = payload["o"]["plugin"].as<JsonObject>();
  auto a = payload["x"]["attributes"].as<JsonObject>();
  auto b = payload["x"]["entities"]["second_sensor"]["attributes"].as<JsonObject>();
  Medicine m = Medicine::read(payload["x"].as<JsonObjectConst>());
  Settings s{};
  s.read(options);
  assert(!m.error && m.size(s, {2026,12,13}).amount==120 && m.size(s,{2030,1,1}).amount==250);
  assert(m.recent(m.last+14399) && !m.recent(m.last+14400));
  assert(!m.can_record(0, {"manual", 120}) && !m.can_record(m.last-1,{"manual", 120}));
  m.drug = "ibuprofen";
  m.birth = "2020-01-01";
  for (auto [age, expected] : vector<pair<int,int>>{{0,50},{1,100},{4,150},{7,200},{10,300}})
    assert(m.size(s, {2020+age,1,1}).amount==expected);
  m.drug = "Custom";
  m.sensor_amount = 42.25;
  assert(m.size(s, {}).amount==42.25);
  m.id.clear();
  Request clear{Action::RESET};
  assert(!clear.build(sent,m));
  lv_init();
  auto *display = lv_display_create(480,480);
  lv_display_set_buffers(display,pixels.data(),nullptr,pixels.size()*4,LV_DISPLAY_RENDER_MODE_FULL);
  lv_display_set_flush_cb(display,flush);
  auto *screen=lv_screen_active();
  lv_obj_set_style_bg_color(screen,theme::color(theme::PAGE),0);
  area = lv_obj_create(screen);
  lv_obj_remove_style_all(area);
  lv_obj_set_style_bg_color(area,theme::color(theme::CARD),0);
  lv_obj_set_style_bg_opa(area,LV_OPA_COVER,0);
  lv_obj_align(area,LV_ALIGN_CENTER,0,0);
  ChildDosimeter p;
  p.setup();
  load_tile();
  snapshot("tile");
  open_row();
  snapshot("details");
  tap("Record");
  assert(!calls && has("Under 4h since last dose"));
  snapshot("confirm");
  tap("Cancel");
  assert(!calls);
  tap("Record"); tap("Confirm");
  assert(calls==1 && service=="child_medication_dosage.give_dose");
  assert(sent["child_id"]=="sample_42" && sent["medicine"]=="paracetamol" && sent["dose_mg"]==120);
  open_row();
  assert(!has("Record"));
  a["total_24h_mg"] = 600;
  card->on_state(payload["x"].as<JsonObjectConst>());
  assert(has("24h limit exceeded") && has("Record"));
  tap("Reset"); tap("Confirm");
  assert(calls==2 && service=="child_medication_dosage.clear_history" && sent.size()==2);
  assert(sent["child_id"]=="sample_42" && sent["medicine"]=="paracetamol");
  now += 16;
  card->on_tick(now);
  a["total_24h_mg"] = 480;
  open_row(true);
  tap("48h log");
  snapshot("history");
  tap("Next"); tap("Remove"); tap("Cancel"); tap("Remove"); tap("Confirm");
  assert(calls==3 && service=="child_medication_dosage.remove_dose");
  assert(sent["dose_mg"]==100 && sent["medicine"]=="ibuprofen" && sent["child_id"]=="sample_42");
  assert(sent["given_at"]==b["dose_events"][1] && sent.size()==4);
  now += 16;
  card->on_tick(now);
  open_row();
  tap("Record");
  a["consult_warning"]="Update child's weight before giving medicine";
  card->on_state(payload["x"].as<JsonObjectConst>());
  assert(!has("Confirm") && !has("Record") && !has("Reset"));
  snapshot("warning");
  a.remove("consult_warning");
  options["show_age"]=false;
  options["show_child_name"]=false;
  options["show_reset_button"]=false;
  options["show_history"]=false;
  options["paracetamol_dose_size"]="250mg tablet";
  open_row();
  assert(!has("Reset") && !has("48h log") && has("14.2 kg"));
  tap("Record");
  assert(has("Sam") && has("250 mg"));
  accept=false;
  tap("Confirm");
  assert(!p.sent && calls==4 && sent["dose_mg"]==250);
  accept=true;
  options["show_dose_button"]=false;
  open_row();
  assert(!has("Record"));
  b["child_id"]="other";
  load_tile();
  finger={20,h-2};
  tile->on_tap();
  assert(!card);
  payload["x"]["state"]="unavailable";
  load_tile();
  finger={20,2};
  tile->on_tap();
  assert(!card && calls==4);
  payload["x"]["state"]="0";
  b["child_id"]="sample_42";
  options["show_history"]=true;
  options["show_dose_button"]=true;
  options["show_reset_button"]=true;
  options["show_child_name"]=true;
  options["show_age"]=true;
  ::ui::configure(143,"compact");
  w=296; h=164;
  open_row();
  snapshot("compact");
  tap("Record");
  while (has("Next")) tap("Next");
  assert(has("Confirm"));
  assert(card->on_back());
  tap("48h log");
  assert(has("Remove") && has("Next"));
  snapshot("compact-log");
  assert(card->on_back());
  assert(!card->on_back());
  // A normal second entity has no mapped timestamp fields. Load its own
  // history on demand, retaining the sensor-driven summary.
  w=440; h=380;
  JsonDocument second;
  second.set(payload["x"]["entities"]["second_sensor"]);
  b.remove("dose_events");
  open_row(true);
  assert(!queries);
  tap("48h log");
  assert(queries==1 && query["data"]["other"]=="sensor.secondary");
  reply(p,second.as<JsonObjectConst>());
  assert(has("Remove"));
  // Both switches on with only ibuprofen selected, exactly as in the editor.
  payload["x"].remove("entities");
  options.remove("second_sensor");
  options["paracetamol_dose_size"]="auto";
  payload["x"]["attributes"].set(second["attributes"]);
  a = payload["x"]["attributes"].as<JsonObject>();
  a["medicine"]="ibuprofen";
  a.remove("drug");
  auto other=second["attributes"].as<JsonObject>();
  other["drug"]="paracetamol";
  load_tile();
  assert(queries==2 && query["data"]["other"].isNull());
  reply(p,second.as<JsonObjectConst>());
  assert(shows("Paracetamol") && shows("Ibuprofen"));
  snapshot("both");
  finger={5,1};
  tile->on_tap();
  assert(card && !has("Record") && queries==3);
  reply(p,second.as<JsonObjectConst>());
  assert(shows("Paracetamol") && has("Record"));
  tap("48h log");
  assert(has("Remove"));
  card->on_back();
  tap("Record");
  assert(has("Paracetamol") && has("120 mg"));
  tap("Confirm");
  assert(calls==5 && sent["medicine"]=="paracetamol" && sent["child_id"]=="sample_42");
  now+=3;
  other["total_24h_mg"]=520;
  reply(p,second.as<JsonObjectConst>());
  assert(!p.sent);
  options["show_paracetamol"]=false;
  uint32_t old=queries;
  open_row();
  assert(queries==old && shows("Ibuprofen") && !shows("Paracetamol"));
  options["show_ibuprofen"]=false;
  load_tile();
  assert(has("Medicines hidden") && queries==old);
  options["show_paracetamol"]=true;
  load_tile();
  reply(p,second.as<JsonObjectConst>());
  assert(shows("Paracetamol") && !shows("Ibuprofen"));
  options["show_ibuprofen"]=true;
  load_tile();
  old=queries;
  load_tile();
  reply(p,second.as<JsonObjectConst>(),old);
  finger={5,1}; tile->on_tap();
  assert(!card);
  other["child_id"]="someone_else";
  reply(p,second.as<JsonObjectConst>());
  finger={5,1}; tile->on_tap();
  assert(!card && calls==5);
  other["child_id"]="sample_42";
  other["drug"]="ibuprofen";
  load_tile();
  reply(p,second.as<JsonObjectConst>());
  finger={5,1}; tile->on_tap();
  assert(!card);
  a["medicine"]="paracetamol";
  w=440; h=140;
  load_tile();
  reply(p,second.as<JsonObjectConst>());
  assert(shows("Paracetamol") && shows("Ibuprofen"));
  snapshot("both-short");
  finger={5,h-1}; tile->on_tap();
  assert(card);
  reply(p,second.as<JsonObjectConst>());
  assert(shows("Ibuprofen"));
  load_tile();
  now+=13;
  tile->on_tick(now);
  finger={5,h-1}; tile->on_tap();
  assert(!card && calls==5);
  card.reset();
  tile.reset();
  assert(p.lookups.empty());
  lv_deinit();
  cout<<"All interaction and model checks passed."<<endl;
}
