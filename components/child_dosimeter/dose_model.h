#pragma once

#include <ArduinoJson.h>
#include <cstdint>
#include <string>

namespace esphome::child_dosimeter {

struct Date {
  int year, month, day;
  bool valid() const;
};

int age_months(const std::string &birth, Date today);
uint32_t epoch_of(const std::string &iso);
std::string number(double value);
std::string mg(double value);

struct Settings {
  std::string title, paracetamol, ibuprofen, second;
  bool show_paracetamol, show_ibuprofen;
  bool name, age, weight, birth, weighed;
  bool medicine, size, count, amount, bar, percent, last, since, rule;
  bool record, reset, history, remove;

  void read(JsonObjectConst options);
  bool visible(const std::string &drug) const;
  const char *partner(const std::string &drug) const;
};

struct Size {
  std::string label;
  double amount = 0;
};

struct Entry {
  std::string timestamp;
  uint32_t at = 0;
  double amount = 0;
};

enum class Action { NONE, RECORD, RESET, REMOVE };

struct Medicine {
  std::string id, name, drug, birth, note, warning;
  uint32_t last = 0, weighed = 0;
  int count = 0, max_count = 0;
  double total = 0, maximum = 0, weight = 0, sensor_amount = 0;
  const char *error = nullptr;

  static Medicine read(JsonObjectConst source);
  Size size(const Settings &settings, Date today) const;
  std::string label() const;
  bool exceeded(double extra = 0) const;
  int percent() const;
  bool recent(uint32_t now) const;
  bool can_edit() const;
  bool can_record(uint32_t now, const Size &size) const;
  bool same_record(const Medicine &other) const;
};

// Keep the target and values that were actually reviewed until confirmation.
struct Request {
  Action action = Action::NONE;
  double amount = 0;
  std::string timestamp;
  const char *build(JsonDocument &fields, const Medicine &med) const;
};

}  // namespace esphome::child_dosimeter
