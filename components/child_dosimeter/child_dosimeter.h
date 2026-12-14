#pragma once

#include "dose_model.h"
#include "esphome/components/smart_display/plugin_api.h"
#include "esphome/core/component.h"

namespace esphome::child_dosimeter {

class Lookup;

class ChildDosimeter : public Component, public tessera::Plugin {
 public:
  void setup() override;
  void on_message(JsonObjectConst message) override;
  tessera::List<Lookup *> lookups;
  uint32_t revision = 0;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // A card gets the tile data directly from Tessera, but only the tile
  // receives inspector options. Copy the selection before opening the card.
  Settings selected;
  int row = 0;
  bool open_log = false;
  std::string selected_id, selected_drug;

  // Shared by duplicate tiles so closing the card cannot submit twice.
  Medicine pending;
  uint32_t sent = 0;
  const char *status(const Medicine &m, uint32_t now);
};

}  // namespace esphome::child_dosimeter
