#pragma once
#include "sm18522ph_addressing.h"
#include "universal_model.h"
class IAddressDriver {
 public:
  virtual ~IAddressDriver() = default;
  virtual const char* id() const = 0;
  virtual bool begin() = 0;
  virtual bool prepare() = 0;
  virtual bool writeSequential(const AddressJob&) = 0;
  virtual bool verify(const AddressJob&) = 0;
  virtual bool supportsWrite() const = 0;
  virtual bool supportsAutoAddress() const = 0;
};
class SM18522PHAddressDriver : public IAddressDriver {
 public:
  explicit SM18522PHAddressDriver(Sm18522phAddressing& existing)
      : existing_(existing) {}
  const char* id() const override { return "sm18522ph"; }
  bool begin() override { return true; }
  bool prepare() override { return !existing_.busy(); }
  bool supportsWrite() const override {
    return SM18522_ENABLE_ADDRESS_WRITE != 0;
  }
  bool supportsAutoAddress() const override { return false; }
  bool writeSequential(const AddressJob& job) override {
    return supportsWrite() && prepare() && existing_.useAddressJob(job) &&
           existing_.writeFromWeb();
  }
  bool verify(const AddressJob& job) override {
    return prepare() && existing_.useAddressJob(job) &&
           existing_.verifyFromWeb();
  }

 private:
  Sm18522phAddressing& existing_;
};
class PlannedAddressDriver : public IAddressDriver {
 public:
  explicit PlannedAddressDriver(const char* name) : name_(name) {}
  const char* id() const override { return name_; }
  bool begin() override { return true; }
  bool prepare() override { return false; }
  bool writeSequential(const AddressJob&) override { return false; }
  bool verify(const AddressJob&) override { return false; }
  bool supportsWrite() const override { return false; }
  bool supportsAutoAddress() const override { return false; }

 private:
  const char* name_;
};
class UCS512AddressDriver : public PlannedAddressDriver {
 public:
  UCS512AddressDriver() : PlannedAddressDriver("ucs512") {}
};
class TM512AddressDriver : public PlannedAddressDriver {
 public:
  TM512AddressDriver() : PlannedAddressDriver("tm512") {}
};
class Hi512AddressDriver : public PlannedAddressDriver {
 public:
  Hi512AddressDriver() : PlannedAddressDriver("hi512") {}
};
class GS851xAddressDriver : public PlannedAddressDriver {
 public:
  GS851xAddressDriver() : PlannedAddressDriver("gs851x") {}
};
