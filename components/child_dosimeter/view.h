#pragma once

#include "child_dosimeter.h"

namespace esphome::child_dosimeter {
namespace ui = tessera::ui;
using tessera::Font;
using tessera::Tone;
using std::string;

struct Line {
  string text;
  Tone tone = Tone::NORMAL;
  bool strong = false;
  int progress = -1;
};
using Lines = tessera::List<Line>;

enum class Key { NONE, RECORD, HISTORY, RESET, REMOVE, CONFIRM, CANCEL, PREVIOUS, NEXT };

struct Button {
  Key key;
  const char *label;
  Tone tone = Tone::NORMAL;
  int item = 0;
};

// LVGL owns all the objects. Reuse them across changes of page, time and theme.
class View {
 public:
  void init(lv_obj_t *parent, int width, int height, bool controls);
  void start() { used_ = bars_ = keys_ = 0; }
  void finish();
  void line(const Line &line, int y, int height, int width = 0);
  void buttons(const tessera::List<Button> &items, int y, int h);
  void key(Button button, int x, int y, int w, int h);
  Button hit(tessera::Point point) const;
  int width, height, body, key_height, gap;
  int bar_top[2] = {-1, -1};

 private:
  struct Target {
    lv_obj_t *box, *caption;
    Button button;
    int x, y, w, h;
  };
  lv_obj_t *parent_;
  tessera::List<lv_obj_t *> labels_;
  lv_obj_t *track_[2]{}, *fill_[2]{};
  Target targets_[6]{};
  size_t used_ = 0;
  int bars_ = 0, keys_ = 0;
};

Date today(uint32_t now);
string when(uint32_t at);
string elapsed(uint32_t at, uint32_t now, const ChildDosimeter &plugin);
string profile(const Medicine &m, const Settings &s, uint32_t now);
string warning(const Medicine &m, const ChildDosimeter &plugin);
Lines information(const Medicine &m, const Settings &s, uint32_t now, const ChildDosimeter &plugin, int width);
void wrap(Lines &lines, const string &text, int width, Tone tone = Tone::NORMAL);

}  // namespace esphome::child_dosimeter
