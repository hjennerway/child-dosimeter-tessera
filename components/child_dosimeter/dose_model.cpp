#include "dose_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace esphome::child_dosimeter {
namespace {

int days_in_month(int year, int month) {
  static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  return days[month - 1] + (month == 2 && leap);
}

int digits(const std::string &s, size_t offset, size_t length) {
  if (offset + length > s.size()) return -1;
  int n = 0;
  for (size_t i = offset; i < offset + length; ++i) {
    if (s[i] < '0' || s[i] > '9') return -1;
    n = n * 10 + (s[i] - '0');
  }
  return n;
}

Date date_of(const std::string &s) {
  if (s.size() < 10 || s[4] != '-' || s[7] != '-') return {};
  return {digits(s, 0, 4), digits(s, 5, 2), digits(s, 8, 2)};
}

bool positive(double n) { return std::isfinite(n) && n > 0; }

}  // namespace

bool Date::valid() const {
  return year >= 1900 && year <= 2106 && month >= 1 && month <= 12 &&
         day >= 1 && day <= days_in_month(year, month);
}

int age_months(const std::string &birth, Date today) {
  const Date d = date_of(birth);
  if (birth.size() != 10 || !today.valid() || !d.valid()) return -1;
  return (today.year - d.year) * 12 + today.month - d.month - (today.day < d.day);
}

// The integration writes datetime.isoformat() with an offset and optional
// microseconds. Only display uses whole seconds. Deletion keeps the input intact.
uint32_t epoch_of(const std::string &s) {
  const Date d = date_of(s);
  if (!d.valid() || d.year < 1970 || s.size() < 20 || s[10] != 'T' || s[13] != ':' || s[16] != ':') return 0;
  const int hour = digits(s, 11, 2), minute = digits(s, 14, 2), second = digits(s, 17, 2);
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return 0;
  size_t pos = 19;
  if (s[pos] == '.') {
    size_t start = ++pos;
    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') ++pos;
    if (start == pos || pos - start > 6) return 0;
  }
  int offset = 0;
  if (pos + 6 == s.size() && (s[pos] == '+' || s[pos] == '-') && s[pos + 3] == ':') {
    int h = digits(s, pos + 1, 2), m = digits(s, pos + 4, 2);
    if (h < 0 || h > 23 || m < 0 || m > 59) return 0;
    offset = (h * 60 + m) * (s[pos] == '+' ? 1 : -1);
  } else if (pos + 1 != s.size() || s[pos] != 'Z') {
    return 0;
  }
  int days = d.day - 1;
  for (int y = 1970; y < d.year; ++y) days += 337 + days_in_month(y, 2);
  for (int m = 1; m < d.month; ++m) days += days_in_month(d.year, m);
  int64_t seconds = days * 86400LL + (hour * 60 + minute - offset) * 60 + second;
  return seconds > 0 && seconds <= UINT32_MAX ? static_cast<uint32_t>(seconds) : 0;
}

std::string number(double value) {
  char buf[32];
  // ArduinoJson can store fractional sensor values as single precision.
  // Keep presentation rounding separate from the original service payload.
  std::snprintf(buf, sizeof(buf), "%.7g", value);
  return buf;
}

std::string mg(double value) { return number(value) + " mg"; }

void Settings::read(JsonObjectConst o) {
  title = o["title"] | "Medication dosage";
  second = o["second_sensor"] | "";
  paracetamol = o["paracetamol_dose_size"] | "auto";
  ibuprofen = o["ibuprofen_dose_size"] | "auto";
  show_paracetamol = o["show_paracetamol"] | true;
  show_ibuprofen = o["show_ibuprofen"] | true;
  name = o["show_child_name"] | true;
  age = o["show_age"] | true;
  weight = o["show_weight"] | true;
  birth = o["show_birth"] | false;
  weighed = o["show_weight_date"] | false;
  medicine = o["show_medicine"] | true;
  size = o["show_dose_size"] | true;
  count = o["show_dose_count"] | true;
  amount = o["show_amount_in_last24h"] | true;
  bar = o["show_bar"] | true;
  percent = o["show_percent"] | false;
  last = o["show_last_dose_time"] | true;
  since = o["show_time_since_last_dose"] | true;
  rule = o["show_rule"] | false;
  record = o["show_dose_button"] | true;
  reset = o["show_reset_button"] | true;
  history = o["show_history"] | true;
  remove = history && (o["show_remove_button"] | true);
}

bool Settings::visible(const std::string &drug) const {
  if (drug == "paracetamol") return show_paracetamol;
  if (drug == "ibuprofen") return show_ibuprofen;
  return true;
}

const char *Settings::partner(const std::string &drug) const {
  if (!second.empty()) return nullptr;
  if (drug == "ibuprofen" && show_paracetamol) return "paracetamol";
  if (drug == "paracetamol" && show_ibuprofen) return "ibuprofen";
  return nullptr;
}

Medicine Medicine::read(JsonObjectConst data) {
  Medicine m;
  const char *state = data["state"] | "";
  if (!*state || !std::strcmp(state, "unavailable") || !std::strcmp(state, "unknown") ||
      (data["stale"] | false) || !data["wait"].isNull()) {
    m.error = "unavailable";
    return m;
  }
  auto a = data["attributes"].as<JsonObjectConst>();
  m.id = a["child_id"] | "";
  m.name = a["child_name"] | "";
  m.drug = a["medicine"] | (a["drug"] | "");
  m.birth = a["date_of_birth"] | "";
  m.weight = a["weight_kg"] | 0.0;
  m.weighed = a["weight_updated_at"] | 0U;
  m.note = a["rule_note"] | "";
  m.warning = a["consult_warning"] | "";
  m.total = a["total_24h_mg"] | -1.0;
  m.maximum = a["max_24h_mg"] | -1.0;
  m.count = a["doses_24h"] | -1;
  m.max_count = a["max_doses_24h"] | -1;
  m.sensor_amount = a["recommended_dose_mg"] | 0.0;
  m.last = a["last_dose_at"] | 0U;
  if (a["last_dose_at"].is<const char *>()) m.last = epoch_of(a["last_dose_at"].as<const char *>());
  // Tessera shortens entity text at 48 UTF-8 bytes. A shortened service
  // target must never address a different child or custom medicine.
  if (m.id.empty() || m.drug.empty() || m.id.size() >= 48 || m.drug.size() >= 48 ||
      m.count < 0 || m.max_count < 0 || !std::isfinite(m.total) || m.total < 0 ||
      !std::isfinite(m.maximum) || m.maximum < 0 || (!m.last && (m.count || m.total || !a["last_dose_at"].isNull())))
    m.error = "invalid";
  return m;
}

Size Medicine::size(const Settings &s, Date today) const {
  const bool para = drug == "paracetamol";
  if (!para && drug != "ibuprofen") return {mg(sensor_amount), sensor_amount};
  const auto &choice = para ? s.paracetamol : s.ibuprofen;
  if (choice == "sensor") return {mg(sensor_amount), sensor_amount};
  // Match the record presets of ChildDosageCard._doseSize. These are log
  // entries, separate from the integration's recommended_dose_mg attribute.
  static const Size p[] = {{"120mg/5ml liquid", 120}, {"250mg/5ml liquid", 250}, {"250mg tablet", 250}};
  static const Size i[] = {{"2.5ml/50mg", 50}, {"5ml/100mg", 100}, {"7.5ml/150mg", 150},
                           {"10ml/200mg", 200}, {"15ml/300mg", 300}};
  if (choice == "auto") {
    int months = age_months(birth, today);
    if (months < 0) return {};
    if (para) return p[months >= 72];
    return i[(months >= 12) + (months >= 48) + (months >= 84) + (months >= 120)];
  }
  if (para) {
    for (const auto &item : p) if (choice == item.label) return item;
  } else {
    for (const auto &item : i) if (choice == item.label) return item;
  }
  return {};
}

std::string Medicine::label() const {
  auto text = drug;
  if (text.find(' ') == std::string::npos && !text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] -= 'a' - 'A';
  return text;
}

bool Medicine::exceeded(double extra) const {
  return total + extra > maximum || count + (extra > 0) > max_count;
}

int Medicine::percent() const {
  return maximum > 0 ? int(std::min(99999.0, std::round(total * 100 / maximum))) : 0;
}

bool Medicine::recent(uint32_t now) const {
  return last && (now < last || now - last < 4 * 3600);
}

bool Medicine::can_edit() const {
  return !error && !id.empty() && !drug.empty() && warning.empty();
}

bool Medicine::can_record(uint32_t now, const Size &size) const {
  return can_edit() && now && now >= last && positive(size.amount) && maximum > 0 && max_count > 0;
}

bool Medicine::same_record(const Medicine &other) const {
  return id == other.id && drug == other.drug && last == other.last && count == other.count && total == other.total;
}

const char *Request::build(JsonDocument &fields, const Medicine &m) const {
  fields.clear();
  if (!m.can_edit()) return nullptr;
  auto data = fields.to<JsonObject>();
  data["child_id"] = m.id;
  data["medicine"] = m.drug;
  if (data["child_id"].isNull() || data["medicine"].isNull() || fields.overflowed()) return nullptr;
  const char *service = nullptr;
  switch (action) {
    case Action::RECORD:
      if (!positive(amount)) return nullptr;
      service = "child_medication_dosage.give_dose";
      data["dose_mg"] = amount;
      break;
    case Action::RESET:
      return "child_medication_dosage.clear_history";
    case Action::REMOVE:
      if (!positive(amount) || !epoch_of(timestamp)) return nullptr;
      service = "child_medication_dosage.remove_dose";
      data["given_at"] = timestamp;
      data["dose_mg"] = amount;
      break;
    default: return nullptr;
  }
  return fields.overflowed() ? nullptr : service;
}
}  // namespace esphome::child_dosimeter
