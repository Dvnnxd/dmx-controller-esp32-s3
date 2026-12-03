#pragma once

#include "sm18522ph_config.h"

class Sm18522phSettingsStore {
 public:
  enum class LoadResult { Loaded, Missing, Invalid, Unavailable };
  virtual ~Sm18522phSettingsStore() {}
  virtual LoadResult load(Sm18522phConfig &out) = 0;
  virtual bool save(const Sm18522phConfig &config) = 0;
};

// A single active plan, committed as one NVS blob. No programming/boot flags.
class Sm18522phNvsSettings : public Sm18522phSettingsStore {
 public:
  LoadResult load(Sm18522phConfig &out) override;
  bool save(const Sm18522phConfig &config) override;
};
