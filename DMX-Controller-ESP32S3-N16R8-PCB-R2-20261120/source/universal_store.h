#pragma once
#include "universal_model.h"
class UniversalStore {
 public:
  enum class Result { Loaded, Missing, Invalid, Unavailable };
  virtual ~UniversalStore() = default;
  virtual Result load(UniversalConfig&) = 0;
  virtual bool save(const UniversalConfig&) = 0;
};
class UniversalNvsStore : public UniversalStore {
 public:
  Result load(UniversalConfig&) override;
  bool save(const UniversalConfig&) override;
};
class UniversalManager {
 public:
  void begin(UniversalStore&, const Sm18522phConfig& legacy);
  const UniversalConfig& config() const { return config_; }
  bool saved() const { return saved_; }
  const std::string& message() const { return message_; }
  bool commit(UniversalConfig candidate);
  bool migrateLegacy(const Sm18522phConfig&);

 private:
  UniversalConfig config_;
  UniversalStore* store_ = nullptr;
  bool saved_ = false;
  std::string message_;
};
