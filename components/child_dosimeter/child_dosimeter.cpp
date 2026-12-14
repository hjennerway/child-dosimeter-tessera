#include "child_dosimeter.h"
#include "view.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace esphome::child_dosimeter {

// Tessera delivers replies to the plugin, potentially after the tile or card
// has gone away. Match by request number and consume inside the next UI tick.
class Lookup {
 public:
  explicit Lookup(ChildDosimeter &owner) : owner_(owner) { owner_.lookups.push_back(this); }
  ~Lookup() {
    auto &list = owner_.lookups;
    list.erase(std::find(list.begin(), list.end(), this));
  }
  Lookup(const Lookup &) = delete;
  bool in_flight() const { return request || ready_; }

  void cancel() {
    request = 0;
    ready_ = false;
    answer_.clear();
  }

  void start(const std::string &entity, uint32_t now, const std::string &other = {}) {
    cancel();
    started = now;
    JsonDocument body;
    body["ask"] = "call_service:script.child_dosimeter_lookup";
    body["data"]["source"] = entity;
    if (!other.empty()) body["data"]["other"] = other;
    if (!body.overflowed()) request = tessera::send(&owner_, body.as<JsonObjectConst>());
    if (!request) ready_ = true;
  }

  void receive(JsonObjectConst msg) {
    request = 0;
    if ((msg["ok"] | false) && !answer_.set(msg["result"])) answer_.clear();
    ready_ = true;
  }

  bool poll(uint32_t now, JsonDocument &result) {
    if (!ready_ && !(request && now - started >= 12)) return false;
    result = std::move(answer_);
    cancel();
    return true;
  }

  uint32_t request = 0, started = 0;

 private:
  ChildDosimeter &owner_;
  JsonDocument answer_;
  bool ready_ = false;
};

void ChildDosimeter::on_message(JsonObjectConst msg) {
  const uint32_t id = msg["re"] | 0U;
  if (!id) return;
  for (auto *lookup : lookups)
    if (lookup->request == id) return lookup->receive(msg);
}

namespace {
using Buttons = tessera::List<Button>;

JsonObjectConst source(JsonObjectConst data, int row) {
  return row ? data["entities"]["second_sensor"].as<JsonObjectConst>() : data;
}

Medicine read_row(JsonObjectConst data, int row) {
  auto m = Medicine::read(source(data, row));
  if (row && !m.error) {
    auto first = Medicine::read(data);
    if (first.error || first.id != m.id) m.error = "mismatch";
    else if (first.drug == m.drug) m.error = "duplicate";
  }
  return m;
}

Medicine matching(JsonObjectConst reply, const std::string &child, const std::string &drug) {
  auto med = Medicine::read(reply);
  if (med.error || med.id != child || med.drug != drug) {
    med = {};
    med.drug = drug;
    med.error = "pair_help";
  }
  return med;
}

void add_dates(Lines &rows, const Medicine &m, const Settings &s, const ChildDosimeter &plugin) {
  if (s.birth && !m.birth.empty()) rows.push_back({string(plugin.text("born")) + "  " + m.birth});
  if (s.weighed && m.weighed) rows.push_back({string(plugin.text("weighed")) + "  " + tessera::date_text(m.weighed)});
}

class DosesTile : public tessera::Tile {
 public:
  explicit DosesTile(ChildDosimeter &plugin) : plugin_(plugin), lookup_(plugin) {}

  void create(const tessera::TileContext &ctx) override {
    view_.init(ctx.parent, ctx.width, ctx.height, false);
    entity_ = ctx.entity;
    index_ = ctx.tile;
    settings_.read(ctx.options);
  }

  void on_state(JsonObjectConst data) override {
    lookup_.cancel();
    meds_[0] = read_row(data, 0);
    meds_[1] = {};
    const uint32_t now = tessera::epoch();
    partner_ = meds_[0].error ? nullptr : settings_.partner(meds_[0].drug);
    if (!settings_.second.empty()) meds_[1] = read_row(data, 1);
    else if (partner_) {
      meds_[1].drug = partner_;
      meds_[1].error = "loading";
      lookup_.start(entity_, now);
    }
    revision_ = plugin_.revision;
    draw(now);
  }

  void on_tick(uint32_t now) override {
    if (partner_) {
      JsonDocument result;
      if (lookup_.poll(now, result)) {
        meds_[1] = matching(result.as<JsonObjectConst>(), meds_[0].id, partner_);
        draw(now);
      }
      if (!lookup_.request && (now - lookup_.started >= 60 || revision_ != plugin_.revision)) {
        revision_ = plugin_.revision;
        lookup_.start(entity_, now);
      }
    }
    if (now / 60 != drawn_ / 60 || meds_[0].recent(now) != meds_[0].recent(drawn_) ||
        meds_[1].recent(now) != meds_[1].recent(drawn_)) draw(now);
  }

  void on_theme() override { draw(tessera::epoch()); }

  void on_tap() override {
    auto tap = tessera::tap_point();
    for (int i = 0; i < 2; ++i) {
      const auto &row = locations_[i];
      if (row.bottom <= row.top || tap.y < row.top || tap.y >= row.bottom || meds_[i].error) continue;
      plugin_.selected = settings_;
      plugin_.row = i;
      plugin_.selected_id = meds_[i].id;
      plugin_.selected_drug = meds_[i].drug;
      plugin_.open_log = settings_.history && row.bar >= 0 && tap.y >= row.bar && tap.y < row.bar + row.step;
      tessera::open_card(plugin_.plugin_id(), "details", entity_, index_,
                         settings_.title.empty() ? plugin_.text("details") : settings_.title);
      return;
    }
  }

 private:
  void draw(uint32_t now) {
    drawn_ = now;
    view_.start();
    locations_[0] = locations_[1] = {};
    const auto &s = settings_;
    int visible[2], n = 0;
    for (int i = 0; i < (partner_ || !s.second.empty() ? 2 : 1); ++i)
      if (s.visible(meds_[i].drug)) visible[n++] = i;
    // Keep the same order and tap destinations whichever sensor was selected.
    if (n == 2 && meds_[0].drug == "ibuprofen" && meds_[1].drug == "paracetamol")
      std::swap(visible[0], visible[1]);

    const int height = view_.height, body = view_.body;
    if (!n || entity_.empty() || height < n * body) {
      const char *key = entity_.empty() ? "choose" : !n ? "hidden" : "details";
      view_.line({plugin_.text(key)}, 0, height);
      if (n && !entity_.empty()) {
        for (int i = 0; i < n; ++i) locations_[visible[i]] = {height * i / n, height * (i+1) / n};
      }
      return view_.finish();
    }
    Lines header;
    const auto &first = meds_[0].error ? meds_[visible[0]] : meds_[0];
    if (!first.error) {
      const string who = profile(first, s, now);
      if (!who.empty()) header.push_back({who, Tone::ACCENT, true});
      if (height >= (n * 4 + int(header.size()) + 1) * body && !s.title.empty())
        header.insert(header.begin(), {s.title, Tone::NORMAL, true});
      add_dates(header, first, s, plugin_);
    }
    int max_header = std::max(0, height / body - n * 2);
    if (!max_header && n == 2 && s.name && height >= (n + 1) * body) max_header = 1;
    if (int(header.size()) > max_header) header.resize(max_header);
    const int reserved = height >= (n * 2 + int(header.size())) * body ? n * 2 : n;
    const int top = header.size() * std::min(body + view_.gap, height / (reserved + int(header.size())));
    for (size_t i = 0; i < header.size(); ++i)
      view_.line(header[i], i * top / header.size(), top / header.size());

    int bar = 0;
    for (int k = 0; k < n; ++k) {
      const int i = visible[k], start = top + (height - top) * k / n;
      const int end = top + (height - top) * (k + 1) / n;
      auto &loc = locations_[i];
      loc.top = k ? start : 0;
      loc.bottom = end;
      const auto &m = meds_[i];
      Lines rows;
      if (m.error) {
        string prefix = s.medicine && !m.drug.empty() ? m.label() + "  " : "";
        rows.push_back({prefix + plugin_.text(m.error), Tone::ALERT});
      } else rows = information(m, s, now, plugin_, view_.width);
      if (rows.empty()) rows.push_back({plugin_.text("view")});
      int shown = std::min(int(rows.size()), (end - start) / body);
      if (shown == 1 && rows.size() > 1 && rows[1].tone == Tone::ALERT) {
        rows[0] = {s.medicine ? m.label() + "  " + rows[1].text : rows[1].text, Tone::ALERT};
      }
      loc.step = std::min(body + 2 * view_.gap, (end - start) / shown);
      int y = start + (end - start - loc.step * shown) / 2;
      for (int j = 0; j < shown; ++j, y += loc.step) {
        view_.line(rows[j], y, loc.step);
        if (rows[j].progress >= 0) loc.bar = view_.bar_top[bar++];
      }
    }
    view_.finish();
  }

  struct Area { int top = 0, bottom = 0, bar = -1, step = 0; };
  ChildDosimeter &plugin_;
  Lookup lookup_;
  const char *partner_ = nullptr;
  uint32_t revision_ = 0;
  View view_;
  Settings settings_{};
  Medicine meds_[2];
  Area locations_[2];
  string entity_;
  int index_ = -1;
  uint32_t drawn_ = 0;
};

struct History {
  tessera::List<Entry> entries;
  bool missing = false, partial = false;

  void read(JsonObjectConst a, const Medicine &med) {
    entries.clear();
    auto flat = a["dose_events"].as<JsonArrayConst>();
    auto amounts = a["amounts"].as<JsonArrayConst>();
    missing = flat.isNull() && amounts.isNull();
    partial = false;
    if (missing) return;
    const bool helper = !flat.isNull();
    const int count = helper ? (flat[0] | -1) : int(amounts.size());
    if (count < 0) partial = true;
    for (int i = 0; i < count; ++i) {
      string time = helper ? (flat[1 + 2 * i] | "") : (a["t" + number(i)] | "");
      double amount = helper ? (flat[2 + 2 * i] | 0.0) : (amounts[i] | 0.0);
      uint32_t epoch = epoch_of(time);
      if (!epoch || amount <= 0 || !std::isfinite(amount) ||
          (!i && epoch != med.last) || (i && epoch > entries.back().at)) {
        partial = true;
        break;
      }
      entries.push_back({time, epoch, amount});
    }
    if (int(entries.size()) < med.count || (!helper && entries.size() < 11 && !a["t" + number(entries.size())].isNull()))
      partial = true;
  }
};

class DoseCard : public tessera::Card {
 public:
  explicit DoseCard(ChildDosimeter &plugin) : plugin_(plugin), lookup_(plugin), settings_(plugin.selected) {}
  void open(const tessera::CardContext &ctx) override {
    view_.init(ctx.parent, ctx.width, ctx.height, true);
    entity_ = ctx.entity;
    automatic_ = plugin_.row && settings_.second.empty();
    log_ = plugin_.open_log;
  }

  void on_state(JsonObjectConst data) override {
    lookup_.cancel();
    if (automatic_) {
      auto first = Medicine::read(data);
      const char *partner = settings_.partner(first.drug);
      med_ = {};
      med_.error = "mismatch";
      active_ = !first.error && first.id == plugin_.selected_id && partner && plugin_.selected_drug == partner;
      if (active_) {
        med_.error = "loading";
        lookup_.start(entity_, tessera::epoch());
      }
      review_ = {};
      return draw(tessera::epoch());
    }
    med_ = read_row(data, plugin_.row);
    if (!med_.error && (med_.id != plugin_.selected_id || med_.drug != plugin_.selected_drug ||
                        !settings_.visible(med_.drug))) med_.error = "invalid";
    if (!med_.error && settings_.history)
      history_.read(source(data, plugin_.row)["attributes"].as<JsonObjectConst>(), med_);
    if (log_) fetch_log();
    updated();
  }

  void updated() {
    // A refresh can change which entry occupies a row or which amount is selected.
    if (review_.action != Action::NONE) {
      review_ = {};
      page_ = 0;
      notice_ = "changed";
    }
    if (!med_.error && plugin_.sent && plugin_.pending.same_record(med_) && !removing_.empty() &&
        !history_.missing && !history_.partial &&
        std::none_of(history_.entries.begin(), history_.entries.end(),
                     [&](const Entry &e) { return e.timestamp == removing_; })) plugin_.sent = 0;
    if (!plugin_.sent) removing_.clear();
    draw(tessera::epoch());
  }

  void on_theme() override { draw(tessera::epoch()); }
  void on_tick(uint32_t now) override {
    if (active_ || (log_ && plugin_.row && history_.missing)) {
      JsonDocument result;
      if (lookup_.poll(now, result)) {
        auto data = result.as<JsonObjectConst>();
        auto other = matching(data, plugin_.selected_id, plugin_.selected_drug);
        // For an explicit second sensor only borrow its log. Keep the
        // subscribed totals and reject mismatches while an update is in flight.
        if (automatic_) med_ = other;
        if (!other.error && !med_.error && med_.same_record(other) && settings_.history)
          history_.read(data["attributes"].as<JsonObjectConst>(), med_);
        updated();
      }
      if (active_ && !lookup_.request && now - lookup_.started >= (plugin_.sent ? 3U : 60U))
        lookup_.start(entity_, now);
    }
    if (now / 60 != drawn_ / 60 || med_.recent(now) != med_.recent(drawn_) ||
        (plugin_.sent && now - plugin_.sent >= 15 && drawn_ - plugin_.sent < 15)) draw(now);
  }

  bool on_back() override {
    if (review_.action != Action::NONE) review_ = {};
    else if (log_) log_ = false;
    else return false;
    page_ = 0;
    notice_ = nullptr;
    draw(tessera::epoch());
    return true;
  }

  void on_tap() override {
    const auto tap = tessera::tap_point();
    auto key = view_.hit(tap);
    if (key.key == Key::NONE && !log_ && settings_.history && view_.bar_top[0] >= 0 &&
        tap.y >= view_.bar_top[0] && tap.y < view_.bar_top[0] + step_) key.key = Key::HISTORY;
    const uint32_t now = tessera::epoch();
    if (med_.error || key.key == Key::NONE) return;
    notice_ = nullptr;
    switch (key.key) {
      case Key::PREVIOUS: --page_; break;
      case Key::NEXT: ++page_; break;
      case Key::CANCEL: on_back(); return;
      case Key::HISTORY: log_ = true; page_ = 0; fetch_log(); break;
      case Key::RECORD:
        review_ = {Action::RECORD, med_.size(settings_, today(now)).amount, ""};
        page_ = 0;
        break;
      case Key::RESET: review_ = {Action::RESET, 0, ""}; page_ = 0; break;
      case Key::REMOVE: {
        if (key.item < 0 || key.item >= int(history_.entries.size())) return;
        const auto &e = history_.entries[key.item];
        review_ = {Action::REMOVE, e.amount, e.timestamp};
        page_ = 0;
        break;
      }
      case Key::CONFIRM: submit(now); break;
      default: return;
    }
    draw(now);
  }

 private:
  const char *tr(const char *key) const { return plugin_.text(key); }

  void fetch_log() {
    if (!automatic_ && !med_.error && plugin_.row && settings_.history && history_.missing)
      lookup_.start(entity_, tessera::epoch(), settings_.second);
  }

  void submit(uint32_t now) {
    const auto size = med_.size(settings_, today(now));
    const bool allowed = (review_.action == Action::RECORD && settings_.record &&
                          med_.can_record(now, size) && review_.amount == size.amount) ||
                         (review_.action == Action::RESET && settings_.reset) ||
                         (review_.action == Action::REMOVE && settings_.remove && log_);
    JsonDocument fields;
    const char *service = review_.build(fields, med_);
    if (!allowed || !service || !now || plugin_.sent ||
        (automatic_ && (lookup_.in_flight() || now - lookup_.started >= 60))) {
      notice_ = "changed";
    } else if (!tessera::action(service, "", fields)) {
      notice_ = "failed";
    } else {
      plugin_.pending = med_;
      plugin_.sent = now;
      ++plugin_.revision;
      if (automatic_) lookup_.start(entity_, now);
      removing_ = review_.timestamp;
    }
    review_ = {};
    page_ = 0;
  }

  void draw(uint32_t now) {
    view_.start();
    drawn_ = now;
    if (med_.error) {
      view_.line({tr(med_.error), Tone::ALERT}, 0, view_.height);
    } else if (review_.action != Action::NONE) {
      confirmation(now);
    } else {
      const char *status = plugin_.status(med_, now);
      if (log_) log_page(now, status);
      else details(now, status);
    }
    view_.finish();
  }

  void details(uint32_t now, const char *status) {
    Lines lines;
    if (notice_ || status) wrap(lines, tr(notice_ ? notice_ : status), view_.width, Tone::BUSY);
    auto heading = profile(med_, settings_, now);
    if (!heading.empty()) lines.push_back({heading, Tone::ACCENT, true});
    auto body = information(med_, settings_, now, plugin_, view_.width);
    lines.insert(lines.end(), body.begin(), body.end());
    add_dates(lines, med_, settings_, plugin_);
    Buttons buttons;
    if (settings_.record && !plugin_.sent && med_.can_record(now, med_.size(settings_, today(now))))
      buttons.push_back({Key::RECORD, tr("record"), med_.recent(now) ? Tone::BUSY : Tone::GOOD});
    if (settings_.history) buttons.push_back({Key::HISTORY, tr("history")});
    if (settings_.reset && !plugin_.sent && med_.can_edit() && now)
      buttons.push_back({Key::RESET, tr("reset"), Tone::ALERT});
    pages(lines, buttons, false);
  }

  void confirmation(uint32_t now) {
    const auto action = review_.action;
    Lines lines;
    const bool give = action == Action::RECORD, reset = action == Action::RESET;
    wrap(lines, tr(give ? "give_title" : reset ? "clear_title" : "remove_title"), view_.width,
         give ? Tone::ACCENT : Tone::ALERT);
    wrap(lines, med_.name.empty() ? med_.id : med_.name, view_.width);
    wrap(lines, med_.label(), view_.width);
    if (!reset) lines.push_back({mg(review_.amount), Tone::NORMAL, true});
    if (give) {
      const auto size = med_.size(settings_, today(now));
      if (size.label != mg(review_.amount)) wrap(lines, size.label, view_.width);
      wrap(lines, tr("check"), view_.width);
      if (med_.recent(now)) {
        wrap(lines, tr("early"), view_.width, Tone::BUSY);
        lines.push_back({elapsed(med_.last, now, plugin_), Tone::BUSY});
        if (now >= med_.last && now - med_.last < 120) wrap(lines, tr("merge"), view_.width, Tone::BUSY);
      }
      if (med_.exceeded(review_.amount)) wrap(lines, tr("would_exceed"), view_.width, Tone::ALERT);
    } else if (!reset) {
      lines.push_back({when(epoch_of(review_.timestamp))});
    } else {
      lines.push_back({number(med_.count) + " " + tr("doses") + "  " + mg(med_.total)});
    }
    pages(lines, {{Key::CANCEL, tr("cancel")}, {Key::CONFIRM, tr("confirm"), Tone::ACCENT}}, true);
  }

  // On a short screen, confirmation is only offered on the last page.
  void pages(const Lines &lines, Buttons buttons, bool review) {
    const int key = view_.key_height, gap = view_.gap;
    int room = view_.height - (buttons.empty() ? 0 : key + gap);
    const int count = lines.size();
    bool paged = count * view_.body > room;
    if (paged && !review) room -= key + gap;
    int capacity = std::max(1, room / view_.body);
    int last = std::max(0, count - 1) / capacity;
    page_ = std::clamp(page_, 0, last);
    if (paged && review && page_ < last) buttons.back() = {Key::NEXT, tr("next"), Tone::ACCENT};
    if (!buttons.empty()) view_.buttons(buttons, view_.height - key, key);
    if (paged && !review) {
      Buttons nav;
      if (page_) nav.push_back({Key::PREVIOUS, tr("prev")});
      if (page_ < last) nav.push_back({Key::NEXT, tr("next")});
      view_.buttons(nav, room + gap, key);
    }
    const int first = page_ * capacity, shown = std::min(count - first, capacity);
    if (!shown) return;
    step_ = std::min(room / shown, view_.body + 2 * gap);
    int top = (room - shown * step_) / 2;
    for (int n = 0; n < shown; ++n) view_.line(lines[first + n], top + n * step_, step_);
  }

  void log_page(uint32_t now, const char *status) {
    const auto &entries = history_.entries;
    const int h = view_.height, w = view_.width, body = view_.body, gap = view_.gap;
    string title = settings_.medicine ? med_.label() + "  " : "";
    view_.line({title + tr("history"), Tone::ACCENT, true}, 0, body + gap);
    int y = body + 2 * gap;
    if (notice_ || status || history_.partial) {
      view_.line({tr(notice_ ? notice_ : status ? status : "partial"), Tone::BUSY}, y, body);
      y += body + gap;
    }
    if (history_.missing || entries.empty()) {
      view_.line({tr(history_.missing && lookup_.request ? "loading" :
                     history_.missing || history_.partial ? "no_log" : "empty")}, y, h - y);
      return;
    }
    const int key = view_.key_height;
    const int row = std::max(key, body * 2) + gap, count = entries.size();
    const bool multiple = row * count > h - y || count > 6;
    const int capacity = std::clamp((h - y - (multiple ? key + gap : 0)) / row, 1, multiple ? 4 : 6);
    const int last = (count - 1) / capacity;
    page_ = std::clamp(page_, 0, last);
    const bool edit = med_.can_edit() && settings_.remove && !plugin_.sent && now;
    int bw = std::max(key, ui::text_width(tr("remove"), Font::BODY) + gap * 2);
    int text = edit ? w - bw - gap : w;
    for (int i = page_ * capacity; i < std::min(count, (page_ + 1) * capacity); ++i, y += row) {
      const auto &e = entries[i];
      view_.line({when(e.at)}, y, body, text);
      view_.line({mg(e.amount) + "  " + elapsed(e.at, now, plugin_), Tone::NORMAL, true}, y + body, body, text);
      if (edit) view_.key({Key::REMOVE, tr("remove"), Tone::ALERT, i}, w - bw, y, bw, key);
    }
    Buttons nav;
    if (page_) nav.push_back({Key::PREVIOUS, tr("prev")});
    if (page_ < last) nav.push_back({Key::NEXT, tr("next")});
    if (!nav.empty()) view_.buttons(nav, h - key, key);
  }

  ChildDosimeter &plugin_;
  Lookup lookup_;
  string entity_;
  bool automatic_ = false, active_ = false;
  const Settings settings_;
  Medicine med_;
  History history_;
  Request review_;
  View view_;
  int page_ = 0, step_ = 0;
  bool log_ = false;
  const char *notice_ = nullptr;
  string removing_;
  uint32_t drawn_ = 0;
};

}  // namespace

const char *ChildDosimeter::status(const Medicine &m, uint32_t now) {
  if (!sent) return nullptr;
  if (m.id == pending.id && m.drug == pending.drug && !pending.same_record(m)) {
    sent = 0;
    return nullptr;
  }
  if (now && (now < sent || now - sent >= 15)) {
    sent = 0;
    return "timeout";
  }
  return "waiting";
}

void ChildDosimeter::setup() {
  add_tile("doses", [this]() { return new DosesTile(*this); });
  add_card("details", [this]() { return new DoseCard(*this); });
}

}  // namespace esphome::child_dosimeter
