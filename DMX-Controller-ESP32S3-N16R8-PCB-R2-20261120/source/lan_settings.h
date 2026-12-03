#pragma once

#include "lan_config.h"

// Strict dotted-decimal IPv4. On failure, out is left unchanged.
bool parseIpv4(const char *text, uint8_t out[4]);

// Static unicast host, /1 through /30 mask, optional same-subnet gateway,
// and an Art-Net loss timeout of 1000 through 60000 milliseconds.
bool validateLanSettings(const LanConfig &config);

class LanSettingsStore {
 public:
  enum class LoadResult { Loaded, Missing, Invalid, Unavailable };
  virtual ~LanSettingsStore() {}
  virtual LoadResult load(LanConfig &out) = 0;
  virtual bool save(const LanConfig &config) = 0;
};

// One committed network-only record. Wiring and universe are never persisted.
class LanNvsSettings : public LanSettingsStore {
 public:
  LoadResult load(LanConfig &out) override;
  bool save(const LanConfig &config) override;
};
