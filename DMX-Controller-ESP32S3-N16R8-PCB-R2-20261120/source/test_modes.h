#pragma once
#include "dmx_controller.h"
#include "universal_model.h"
class LanController;
class Sm18522phAddressing;

class TestModes {
 public:
  explicit TestModes(DmxController &dmx) : dmx_(dmx) {}
  void printHelp();
  void setEmergencyLock(bool locked){emergencyLocked_=locked;}
  void setSourceHook(void (*hook)(bool,void*),void* context){sourceHook_=hook;sourceContext_=context;}
  void attachPatch(const UniversalConfig &patch) { patch_ = &patch; }
  bool startPatchTest(uint8_t mode, uint8_t output, uint16_t fixture, uint16_t segment, uint32_t delayMs);
  bool startJobVerify(const AddressJob&, bool automatic, uint32_t delayMs);
  bool stepJobVerify(int direction);
  void stopJobVerify();
  bool jobVerifyActive() const { return mode_ == Mode::JobVerify; }
  bool jobVerifyReviewed() const;
  const AddressTarget* jobVerifyTarget() const;
  size_t jobVerifyCount() const { return verifyTargets_.size(); }
  bool patchTestActive() const { return mode_ == Mode::PatchTest || mode_ == Mode::JobVerify; }
  uint8_t testingOutput() const { return testOutput_; }
  uint8_t testingMode() const { return testMode_; }
  uint16_t testingFixture() const;
  uint16_t testingSegment() const;
  bool startScene(uint8_t effect, uint8_t r, uint8_t g, uint8_t b, uint8_t w,
                  uint8_t brightness, uint32_t period);
  bool localActive() const { return mode_ != Mode::Idle; }
  bool sceneActive() const { return mode_ == Mode::Scene; }
  uint8_t sceneEffect() const { return effect_; }
  void pollSerial();
  void update(uint32_t now);
  void cancelTimedTest() { mode_ = Mode::Idle; verifyTargets_.clear(); verifySeen_.clear(); }
  void attachLan(LanController &lan) { lan_ = &lan; }
  void attachAddressing(Sm18522phAddressing &addressing) { addressing_ = &addressing; }

 private:
  bool emergencyLocked_=false;
  enum class Mode { Idle, Rgbw, Scanner, Manual, Segment, AllOn, Scene, PatchTest, JobVerify };
  std::vector<AddressTarget> verifyTargets_;
  std::vector<bool> verifySeen_;
  size_t verifyIndex_ = 0;
  bool verifyAuto_ = false;
  void renderJobVerify(uint32_t now);
  void (*sourceHook_)(bool,void*)=nullptr;
  void* sourceContext_=nullptr;
  DmxController &dmx_;
  LanController *lan_ = nullptr;
  Sm18522phAddressing *addressing_ = nullptr;
  const UniversalConfig *patch_ = nullptr;
  std::vector<AddressTarget> testTargets_;
  uint8_t testMode_ = 0, testOutput_ = 0;
  uint32_t testDelay_ = 500, testStarted_ = 0;
  void renderPatchTest(uint32_t now);
  Mode mode_ = Mode::Idle;
  uint8_t effect_ = 0, color_[4] = {255, 0, 0, 0}, brightness_ = 255;
  uint32_t period_ = 3000, rendered_ = 0;
  void renderScene(uint32_t now);
  uint16_t step_ = 0;
  uint32_t started_ = 0;
  char line_[64] = {};
  size_t length_ = 0;
  bool overflow_ = false;
  void command(char *line);
  void start(Mode mode);
  void applyStep();
  void stop();
  void selectLocal();
};
