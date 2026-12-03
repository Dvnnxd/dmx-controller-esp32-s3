#pragma once
#include <stdint.h>
#include <string.h>

struct WifiSettings {
  bool enabled = false;
  char ssid[33] = {};
  char password[65] = {};
};
bool validWifiSettings(const WifiSettings &settings);
class WifiSettingsStore {
 public:
  virtual ~WifiSettingsStore() = default;
  virtual bool load(WifiSettings &out) = 0;
  virtual bool save(const WifiSettings &settings) = 0;
};
class WifiNvsSettings : public WifiSettingsStore {
 public:
  bool load(WifiSettings &out) override;
  bool save(const WifiSettings &settings) override;
};
