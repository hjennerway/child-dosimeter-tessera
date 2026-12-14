#include "view.h"

#include <algorithm>
#include <cstdio>

namespace esphome::child_dosimeter {
namespace {
void show(lv_obj_t *obj, bool visible) {
  if (visible) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}
void place(lv_obj_t *obj, int x, int y, int w, int h) {
  lv_obj_set_pos(obj, x, y);
  lv_obj_set_size(obj, w, h);
  show(obj, true);
}
void append(string &text, const string &value) {
  if (!text.empty()) text += "  ";
  text += value;
}
}  // namespace

void View::init(lv_obj_t *parent, int w, int h, bool controls) {
  parent_ = parent;
  width = w;
  height = h;
  gap = std::max(1, ui::px(5));
  body = std::max(1, ui::line_height(Font::BODY));
  key_height = std::max(ui::mm(7), body + 2 * gap);
  for (int i = 0; i < (controls ? 1 : 2); ++i) {
    track_[i] = ui::block(parent, theme::TRACK);
    fill_[i] = ui::block(parent, theme::TRACK);
  }
  if (controls) {
    for (auto &target : targets_) {
      target.box = ui::block(parent, theme::BUTTON);
      ui::takes_taps(target.box);
      target.caption = ui::label(target.box, Font::BODY);
      lv_obj_set_style_text_align(target.caption, LV_TEXT_ALIGN_CENTER, 0);
    }
  }
  finish();
}

void View::finish() {
  for (size_t i = used_; i < labels_.size(); ++i) show(labels_[i], false);
  for (int i = bars_; i < 2; ++i) {
    bar_top[i] = -1;
    if (track_[i]) {
      show(track_[i], false);
      show(fill_[i], false);
    }
  }
  for (int i = keys_; i < 6; ++i) if (targets_[i].box) show(targets_[i].box, false);
}

void View::line(const Line &value, int y, int h, int w) {
  if (!w) w = width;
  if (value.progress >= 0) {
    const int i = bars_++;
    bar_top[i] = y;
    const int bh = std::max(2, std::min(h, ui::px(9))), top = y + (h - bh) / 2;
    const int filled = (w * std::min(100, value.progress) + 50) / 100;
    place(track_[i], 0, top, w, bh);
    ui::set_fill(track_[i], Tone::NORMAL, theme::TRACK);
    if (filled) {
      place(fill_[i], 0, top, filled, bh);
      ui::set_fill(fill_[i], value.progress >= 90 ? Tone::ALERT :
                              value.progress >= 60 ? Tone::BUSY : Tone::GOOD, theme::TRACK);
    } else show(fill_[i], false);
    return;
  }
  Font font = Font::BODY;
  if (value.strong && ui::line_height(Font::TITLE) <= h && ui::text_width(value.text, Font::TITLE) <= w)
    font = Font::TITLE;
  if (used_ == labels_.size()) labels_.push_back(ui::label(parent_, font));
  auto *label = labels_[used_++];
  ui::set_font(label, font);
  const int lh = ui::line_height(font);
  place(label, 0, y + std::max(0, (h - lh) / 2), w, std::min(h, lh));
  ui::set_tone(label, value.tone, value.strong ? theme::INK : theme::SLATE);
  ui::set_text(label, value.text);
  ui::marquee(label, ui::text_width(value.text, font) > w);
}

void View::buttons(const tessera::List<Button> &items, int y, int h) {
  const int n = items.size();
  for (int i = 0; i < n; ++i) {
    const int left = (width + gap) * i / n, right = (width + gap) * (i + 1) / n - gap;
    key(items[i], left, y, right - left, h);
  }
}

void View::key(Button b, int x, int y, int w, int h) {
  if (keys_ == 6 || w <= 0 || h <= 0) return;
  auto &target = targets_[keys_++];
  target = {target.box, target.caption, b, x, y, w, h};
  place(target.box, x, y, w, h);
  const bool primary = b.tone == Tone::ACCENT;
  ui::set_fill(target.box, Tone::NORMAL, primary ? theme::ACCENT : theme::BUTTON);
  ui::set_tone(target.caption, primary ? Tone::NORMAL : b.tone, primary ? theme::ON_ACCENT : theme::INK);
  const Font font = ui::text_width(b.label, Font::BODY_LARGE) + gap <= w &&
                    ui::line_height(Font::BODY_LARGE) <= h ? Font::BODY_LARGE : Font::BODY;
  ui::set_font(target.caption, font);
  const int lh = ui::line_height(font);
  place(target.caption, 0, (h - lh) / 2, w, lh);
  ui::set_text(target.caption, b.label);
}

Button View::hit(tessera::Point p) const {
  for (int i = 0; i < keys_; ++i) {
    const auto &k = targets_[i];
    if (p.x >= k.x && p.x < k.x + k.w && p.y >= k.y && p.y < k.y + k.h) return k.button;
  }
  return {Key::NONE, ""};
}

Date today(uint32_t now) {
  if (!now) return {};
  auto t = tessera::local_time(now);
  return {t.year, t.month, t.day};
}

string when(uint32_t at) {
  auto d = tessera::local_time(at);
  char date[16];
  std::snprintf(date, sizeof(date), "%02d/%02d ", d.day, d.month);
  return date + tessera::clock_text(at);
}

string elapsed(uint32_t at, uint32_t now, const ChildDosimeter &p) {
  if (!at || !now || at > now) return p.text("unknown");
  int minutes = (now - at) / 60;
  if (!minutes) return p.text("just");
  string text = minutes >= 60 ? number(minutes / 60) + "h " : "";
  return text + number(minutes % 60) + "m " + p.text("ago");
}

string profile(const Medicine &m, const Settings &s, uint32_t now) {
  string line;
  if (s.name) append(line, m.name.empty() ? m.id : m.name);
  if (s.age) {
    const int months = age_months(m.birth, today(now));
    if (months >= 0) append(line, months < 24 ? number(months) + "mo" : number(months / 12) + "y");
  }
  if (s.weight && m.weight > 0) append(line, number(m.weight) + " kg");
  return line;
}

string warning(const Medicine &m, const ChildDosimeter &p) {
  // Restore the integration's known messages when Tessera shortened the text.
  if (m.warning.find("Update child's weight") == 0) return p.text("weight_warning");
  if (m.warning.find("Consult a doctor if child is less than 3") == 0) return p.text("young_warning");
  return m.warning;
}

// Word wrap review text explicitly so all lines can be paged on small screens.
void wrap(Lines &out, const string &text, int width, Tone tone) {
  string rest = text;
  while (!rest.empty()) {
    size_t pos = rest.size();
    if (ui::text_width(rest, Font::BODY) > width) {
      while (pos > 1 && ui::text_width(rest.substr(0, pos), Font::BODY) > width) {
        --pos;
        while (pos && (rest[pos] & 0xc0) == 0x80) --pos;
      }
      if (!pos) pos = rest.size();
      auto space = rest.rfind(' ', pos);
      if (space != string::npos && space > 0) pos = space;
    }
    out.push_back({rest.substr(0, pos), tone});
    rest.erase(0, pos);
    while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
  }
}

Lines information(const Medicine &m, const Settings &s, uint32_t now, const ChildDosimeter &p, int width) {
  Lines rows;
  string heading = s.medicine ? m.label() : "";
  string count = s.count ? number(m.count) + "/" + number(m.max_count) + " " + p.text("doses") : "";
  if (!heading.empty() && !count.empty() && ui::text_width(heading + "  " + count, Font::BODY) <= width) {
    append(heading, count);
    count.clear();
  }
  if (!heading.empty()) rows.push_back({heading, Tone::NORMAL, true});
  if (!m.warning.empty()) wrap(rows, warning(m, p), width, Tone::ALERT);
  if (m.exceeded()) rows.push_back({p.text("over"), Tone::ALERT});
  if (!now || m.last > now) rows.push_back({p.text(!now ? "clock" : "clock_error"), Tone::BUSY});
  if (s.since && m.last) rows.push_back({elapsed(m.last, now, p), m.recent(now) ? Tone::BUSY : Tone::NORMAL});
  if ((s.last || s.since) && !m.last) rows.push_back({p.text("none")});
  if (!count.empty()) rows.push_back({count, Tone::NORMAL, true});
  if (s.bar && m.warning.empty()) rows.push_back({"", Tone::NORMAL, false, m.percent()});
  string amount = s.amount ? "24h  " + number(m.total) + " / " + mg(m.maximum) : "";
  if (s.percent) append(amount, number(m.percent()) + "%");
  if (!amount.empty()) rows.push_back({amount});
  if (s.last && m.last) rows.push_back({string(p.text("last")) + "  " + when(m.last)});
  if (s.size) {
    const auto size = m.size(s, today(now));
    rows.push_back({size.label.empty() ? p.text("invalid_size") : string(p.text("size")) + "  " + size.label});
  }
  if (s.rule && !m.note.empty()) wrap(rows, m.note, width);
  return rows;
}
}  // namespace esphome::child_dosimeter
