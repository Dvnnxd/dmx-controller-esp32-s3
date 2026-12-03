#include "test_modes.h"
#include "diagnostics_runtime.h"
#include "lan_controller.h"
#include "sm18522ph_addressing.h"
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <algorithm>
#include <utility>

void TestModes::printHelp() {
  Serial.println("\nCommands:");
  Serial.println("1 = RGBW Test\n2 = DMX Channel Scanner\n3 = Manual Channel Test");
  Serial.println("4 = Segment Test\n5 = All Channels ON\n0 = All OFF\nh = Help");
  Serial.println("s = Stop test / OFF\nch <1-512> <0-255> = Set channel (manual)");
  Serial.println("clear = All OFF\nshow = List active channels");
  Serial.println("net = Art-Net control\nip = LAN status / IP / counters");
  Serial.println("Tes lokal mengendalikan kedua output; Art-Net memakai universe terpisah.");
  Serial.println("addr status|fixtures [n]|segments [n]|channels [n]|start [n]");
  Serial.println("addr output [1|2]|preview|save|verify");
  Serial.println("Perubahan konfigurasi addr otomatis disimpan; addr save menyimpan defaults/current plan.");
#if SM18522_ENABLE_ADDRESS_WRITE
  Serial.println("Tulis alamat hanya melalui browser; addr write / addr trial write dinonaktifkan.");
#else
  Serial.println("Address write disabled in this build.");
#endif
  Serial.println("Kirim perintah dengan Enter / Newline atau CRLF.");
}

void TestModes::selectLocal() {
  if (lan_) lan_->setEnabled(false);
}

void TestModes::stop() {
  if(sourceHook_)sourceHook_(false,sourceContext_);
  selectLocal();
  mode_ = Mode::Idle;
  dmx_.clear();
  Serial.println("All OFF. DMX transmission tetap berjalan.");
  printHelp();
}

void TestModes::start(Mode mode) {
  if (patch_ && (mode == Mode::Rgbw || mode == Mode::Segment)) {
    startPatchTest(mode == Mode::Rgbw ? 4 : 2, patch_->activeOutput, 1, 1, 500);
    return;
  }
  selectLocal();
  mode_ = mode;
  step_ = mode == Mode::Scanner ? 1 : 0;
  applyStep();
  started_ = millis();
}

void TestModes::applyStep() {
  uint8_t frame[DMX_PACKET_SIZE] = {};
  const auto geometry = addressing_ ? addressing_->config() : Sm18522phConfig();
  if (mode_ == Mode::Rgbw) {
    const char *names[] = {"RED", "GREEN", "BLUE", "WHITE", "ALL RGBW", "OFF"};
    if (step_ < 4) {
      for (unsigned segment = 0; segment < geometry.totalIC(); ++segment)
        if (step_ < geometry.channelsPerIC) frame[geometry.startAddress + segment * geometry.channelsPerIC + step_] = 255;
    } else if (step_ == 4) {
      memset(frame + geometry.startAddress, 255, geometry.totalChannels());
    }
    dmx_.replaceFrame(frame);
    Serial.printf("RGBW: %s (%u ms)\n", names[step_], step_ == 5 ? 2000 : 3000);
  } else if (mode_ == Mode::Scanner) {
    frame[step_] = 255;
    dmx_.replaceFrame(frame);
    Serial.printf("Scanning CH%03u\n", step_);
  } else if (mode_ == Mode::Segment) {
    memset(frame + geometry.startAddress + step_ * geometry.channelsPerIC, 255, geometry.channelsPerIC);
    dmx_.replaceFrame(frame);
    Serial.printf("Segment %u: CH%u-%u (2000 ms)\n", step_ + 1,
                  geometry.startAddress + step_ * geometry.channelsPerIC, geometry.startAddress + (step_ + 1) * geometry.channelsPerIC - 1);
  }
}

void TestModes::update(uint32_t now) {
  if (addressing_ && addressing_->busy()) {
    cancelTimedTest();
    return;
  }
  if (mode_ == Mode::JobVerify) { renderJobVerify(now); return; }
  if (mode_ == Mode::PatchTest) { renderPatchTest(now); return; }
  if (mode_ == Mode::Scene) { renderScene(now); return; }
  uint32_t duration;
  uint16_t last;
  switch (mode_) {
    case Mode::Rgbw: duration = step_ == 5 ? 2000 : 3000; last = 5; break;
    case Mode::Scanner: duration = 300; last = 512; break;
    case Mode::Segment: duration = 2000; last = (addressing_ ? addressing_->config().totalIC() : Sm18522phConfig().totalIC()) - 1; break;
    default: return;
  }
  if (static_cast<uint32_t>(now - started_) < duration) return;
  if (step_ == last) {
    Serial.println("Test selesai.");
    stop();
    return;
  }
  ++step_;
  applyStep();
  started_ = millis();
}

static bool parseNumber(const char *text, long min, long max, long &result) {
  if (!text || !*text) return false;
  // Decimal digits only: reject sign, fractions, suffixes, and overflow.
  for (const char *p = text; *p; ++p) if (*p < '0' || *p > '9') return false;
  errno = 0;
  char *end = nullptr;
  result = strtol(text, &end, 10);
  return errno != ERANGE && *end == '\0' && result >= min && result <= max;
}

void TestModes::command(char *line) {
  if (diagnostics.serialCommand(line, addressing_ && addressing_->busy())) return;
  if(emergencyLocked_ && strcmp(line,"ip") && strcmp(line,"show") && strcmp(line,"h") && strcmp(line,"addr status")){Serial.println("EMERGENCY OFF ACTIVE: command blocked until CLEAR_EMERGENCY");return;}
  if (addressing_ && !strcmp(line,"addr abort")) { cancelTimedTest(); addressing_->abortToNormal(); return; }
  if (patch_ && !strcmp(line,"addr verify")) {
    const auto jobs=buildAddressJobs(*patch_,patch_->activeOutput);
    if (jobs.size()!=1 || !startJobVerify(jobs[0],true,500)) Serial.println("ERROR: pilih AddressJob pada web; patch kosong/overflow/mixed atau busy.");
    return;
  }
  if (addressing_) {
    bool handled = addressing_->handleCommand(line);
    // Cancel any old timed test as soon as verify takes ownership.
    if (addressing_->busy()) mode_ = Mode::Idle;
    if (handled) return;
  }
  char *context = nullptr;
  char *op = strtok_r(line, " \t", &context);
  if (!op) return;
  char *a = strtok_r(nullptr, " \t", &context);
  char *b = strtok_r(nullptr, " \t", &context);
  char *extra = strtok_r(nullptr, " \t", &context);
  if (strcmp(op, "ch") == 0) {
    long channel, value;
    if (extra || !parseNumber(a, 1, 512, channel) || !parseNumber(b, 0, 255, value)) {
      Serial.println("ERROR: gunakan ch <1-512> <0-255>. Buffer tidak berubah.");
      return;
    }
    // Entering manual from a running test starts with a clean universe.
    selectLocal();
    if (mode_ != Mode::Manual) dmx_.clear();
    mode_ = Mode::Manual;
    dmx_.setChannel(static_cast<uint16_t>(channel), static_cast<uint8_t>(value));
    Serial.printf("CH%03ld = %ld\n", channel, value);
    return;
  }
  if (a) {
    Serial.println("ERROR: argumen tambahan tidak valid.");
    return;
  }
  if (!strcmp(op, "0") || !strcmp(op, "s") || !strcmp(op, "clear")) stop();
  else if (!strcmp(op, "ip")) { if (lan_) lan_->printStatus(); }
  else if (!strcmp(op, "net")) {
    if(sourceHook_)sourceHook_(true,sourceContext_);
    if (lan_ && lan_->setEnabled(true)) {
      mode_ = Mode::Idle;
      Serial.println("Art-Net active; menunggu frame baru. 0 = OFF dan kembali lokal.");
    }
  }
  else if (!strcmp(op, "h")) printHelp();
  else if (!strcmp(op, "1")) start(Mode::Rgbw);
  else if (!strcmp(op, "2")) start(Mode::Scanner);
  else if (!strcmp(op, "4")) start(Mode::Segment);
  else if (!strcmp(op, "3")) {
    selectLocal();
    dmx_.clear();
    mode_ = Mode::Manual;
    Serial.println("Manual: ch 1 255 / ch 12 128 / clear / show. Mulai dari All OFF.");
  } else if (!strcmp(op, "5")) {
    selectLocal();
    mode_ = Mode::AllOn;
    dmx_.setRange(1, 512, 255);
    Serial.println("WARNING:\nALL 512 DMX CHANNELS = 255\nGunakan hanya untuk test singkat.\nTekan 0 untuk OFF.");
  } else if (!strcmp(op, "show")) {
    unsigned count = 0;
    for (unsigned output = 0; output < 2; ++output) {
      for (uint16_t ch = 1; ch <= 512; ++ch) {
        uint8_t value = dmx_.getChannel(ch, output);
        if (value) { Serial.printf("DMX%u CH%03u = %u\n", output + 1, ch, value); ++count; }
      }
    }
    Serial.printf("%u channel aktif.\n", count);
  } else Serial.println("ERROR: perintah tidak dikenal. Ketik h untuk bantuan.");
}

void TestModes::pollSerial() {
  // Bound work per loop, even if a host continuously floods serial input.
  for (unsigned n = 0; n < 128 && Serial.available(); ++n) {
    char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (overflow_) Serial.println("ERROR: baris terlalu panjang; perintah dibuang.");
      else if (length_) { line_[length_] = '\0'; command(line_); }
      length_ = 0;
      overflow_ = false;
    } else if (!overflow_) {
      if (c == '\b' || c == 127) { if (length_) --length_; }
      else if (c == '\t' || (c >= 32 && c <= 126)) {
        if (length_ < sizeof(line_) - 1) line_[length_++] = c;
        else overflow_ = true;
      } else overflow_ = true;
    }
  }
}

// Scene frames follow the saved patch, leaving all unpatched channels OFF.
bool TestModes::startScene(uint8_t effect, uint8_t r, uint8_t g, uint8_t b,
                           uint8_t w, uint8_t brightness, uint32_t period) {
  if (!addressing_ || addressing_->busy() || effect > 3 || period < 100 || period > 60000) return false;
  if (patch_) {
    if (!outputFits(*patch_,patch_->activeOutput) || !usedChannels(*patch_,patch_->activeOutput)) return false;
    testTargets_ = patchTargets(*patch_,patch_->activeOutput); testOutput_ = patch_->activeOutput;
  } else if (!addressing_->config().valid() || addressing_->config().channelsPerIC != 4) return false;
  verifyTargets_.clear();verifySeen_.clear();
  selectLocal(); dmx_.clear(); mode_ = Mode::Scene;
  effect_ = effect; color_[0] = r; color_[1] = g; color_[2] = b; color_[3] = w;
  brightness_ = brightness; period_ = period; started_ = millis(); rendered_ = started_ - 30;
  renderScene(started_); return true;
}
void TestModes::renderScene(uint32_t now) {
  if (uint32_t(now - rendered_) < 30) return;
  rendered_ = now;
  const auto &patch = addressing_->config();
  uint8_t frame[DMX_PACKET_SIZE] = {};
  const uint32_t elapsed = now - started_;
  const uint32_t step = elapsed / period_;
  const uint32_t phase = elapsed % period_;
  static const uint8_t palette[6][3] = {{255,0,0},{255,255,0},{0,255,0},{0,255,255},{0,0,255},{255,0,255}};
  if (patch_) {
    for (size_t ic=0; ic<testTargets_.size(); ++ic) {
      const auto &t=testTargets_[ic];const auto &f=*findFixture(*patch_,t.fixtureProfileId);
      for (unsigned ch=0; ch<f.channelOrder.size(); ++ch) {
        const auto &label=f.channelOrder[ch];int component=label=="R"?0:label=="G"?1:label=="B"?2:(label=="W"||label=="WW"||label=="CW")?3:-1;
        unsigned value=component>=0?color_[component]:label=="Dimmer"?255:0;
        if (effect_==1||effect_==2) { value=component>=0&&component<3?palette[step%6][component]:label=="Dimmer"?255:0;
          if(effect_==2&&component>=0&&component<3)value=(value*(period_-phase)+palette[(step+1)%6][component]*phase)/period_; }
        if(effect_==3&&ic!=step%testTargets_.size())value=0;
        frame[t.startChannel+ch]=value*brightness_/255;
      }
    }
    dmx_.replaceFrame(frame,testOutput_);return;
  }
  for (unsigned ic = 0; ic < patch.totalIC(); ++ic) {
    for (unsigned ch = 0; ch < 4; ++ch) {
      unsigned value = color_[ch];
      if (effect_ == 1 || effect_ == 2) {
        value = ch == 3 ? 0 : palette[step % 6][ch];
        if (effect_ == 2 && ch < 3)
          value = (value * (period_ - phase) + palette[(step + 1) % 6][ch] * phase) / period_;
      }
      if (effect_ == 3 && ic != step % patch.totalIC()) value = 0;
      frame[patch.startAddress + ic * 4 + ch] = value * brightness_ / 255;
    }
  }
  dmx_.replaceFrame(frame, patch.output);
}

uint16_t TestModes::testingFixture() const {if(jobVerifyActive()) return verifyTargets_[verifyIndex_].fixtureIndex;return patchTestActive()&&!testTargets_.empty()?testTargets_[testMode_==2?step_:0].fixtureIndex:0;}
uint16_t TestModes::testingSegment() const {if(jobVerifyActive()) return verifyTargets_[verifyIndex_].segmentIndex;return patchTestActive()&&!testTargets_.empty()?testTargets_[testMode_==2?step_:0].segmentIndex:0;}
bool TestModes::startPatchTest(uint8_t mode,uint8_t output,uint16_t fixture,uint16_t segment,uint32_t delayMs){
 if(!patch_||!addressing_||addressing_->busy()||mode>5||output>1||delayMs<100||delayMs>60000||!outputFits(*patch_,output))return false;
 auto targets=patchTargets(*patch_,output);
 if(mode<2||mode==5) targets.erase(std::remove_if(targets.begin(),targets.end(),[&](const AddressTarget&t){return t.fixtureIndex!=fixture||(mode==1&&t.segmentIndex!=segment);}),targets.end());
 if(targets.empty())return false;
 verifyTargets_.clear();verifySeen_.clear();
 selectLocal();dmx_.clear();testTargets_=std::move(targets);testMode_=mode;testOutput_=output;testDelay_=mode==5?500:delayMs;
 step_=0;testStarted_=millis();mode_=Mode::PatchTest;renderPatchTest(testStarted_);return true;
}
void TestModes::renderPatchTest(uint32_t now){
 if(testMode_>=2&&uint32_t(now-testStarted_)>=testDelay_){testStarted_=now;++step_;unsigned count=testMode_==2?testTargets_.size():testMode_==3?3:testMode_==5?6:4;if(step_>=count){dmx_.clear();mode_=Mode::Idle;if(lan_)lan_->setEnabled(true);return;}}
 uint8_t frame[DMX_PACKET_SIZE]={};
 for(unsigned i=0;i<testTargets_.size();++i){if(testMode_==2&&i!=step_)continue;const auto&t=testTargets_[i];const auto &f=*findFixture(*patch_,t.fixtureProfileId);
  for(unsigned ch=0;ch<f.channelOrder.size();++ch){const auto &label=f.channelOrder[ch];bool light=label=="R"||label=="G"||label=="B"||label=="W"||label=="WW"||label=="CW";
   if(testMode_==3||testMode_==4){const char *wanted[]={"R","G","B","W"};light=label==wanted[step_]||(step_==3&&(label=="WW"||label=="CW"));}
   frame[t.startChannel+ch]=(light||label=="Dimmer")&&!(testMode_==5&&step_%2)?255:0;
  }
 }dmx_.replaceFrame(frame,testOutput_);
}

bool TestModes::startJobVerify(const AddressJob& job, bool automatic, uint32_t delayMs) {
  if (!patch_ || !addressing_ || addressing_->busy() || job.outputIndex>1 ||
      !outputFits(*patch_,job.outputIndex) || job.targets.empty() || delayMs<100 || delayMs>60000) return false;
  // Accept only the exact generated job, never arbitrary client channel ranges.
  auto jobs=buildAddressJobs(*patch_,job.outputIndex);
  auto found=std::find_if(jobs.begin(),jobs.end(),[&](const AddressJob& j){return j.icProfileId==job.icProfileId;});
  if(found==jobs.end() || found->targets.size()!=job.targets.size()) return false;
  verifyTargets_=found->targets; verifySeen_.assign(verifyTargets_.size(),false);
  verifyIndex_=0; verifyAuto_=automatic; testOutput_=job.outputIndex;testMode_=automatic?7:6;
  testDelay_=delayMs; testStarted_=millis();selectLocal();dmx_.clear();mode_=Mode::JobVerify;
  renderJobVerify(testStarted_);return true;
}
bool TestModes::stepJobVerify(int direction) {
  if(!jobVerifyActive() || (direction!=1 && direction!=-1) ||
     (direction<0 && verifyIndex_==0) || (direction>0 && verifyIndex_+1>=verifyTargets_.size())) return false;
  verifyAuto_=false; testMode_=6; verifyIndex_+=direction; testStarted_=millis();renderJobVerify(testStarted_);return true;
}
void TestModes::stopJobVerify() {
  if(!jobVerifyActive()) return;
  dmx_.clear();mode_=Mode::Idle;if(lan_)lan_->setEnabled(true);
  addressing_->runtime().record(DriverState::IDLE,"Verify stopped/finished; technician confirmation still required");
}
bool TestModes::jobVerifyReviewed() const {
  return !verifySeen_.empty() && std::all_of(verifySeen_.begin(),verifySeen_.end(),[](bool v){return v;});
}
const AddressTarget* TestModes::jobVerifyTarget() const {
  return verifyTargets_.empty()?nullptr:&verifyTargets_[verifyIndex_];
}
void TestModes::renderJobVerify(uint32_t now) {
  if(verifyAuto_ && uint32_t(now-testStarted_)>=testDelay_) {
    if(verifyIndex_+1>=verifyTargets_.size()) { stopJobVerify();return; }
    ++verifyIndex_;testStarted_=now;
  }
  uint8_t frame[DMX_PACKET_SIZE]={};const auto& t=verifyTargets_[verifyIndex_];
  for(unsigned ch=t.startChannel;ch<=t.endChannel;++ch)frame[ch]=255;
  dmx_.replaceFrame(frame,testOutput_);verifySeen_[verifyIndex_]=true;
  if(addressing_->runtime().state!=DriverState::VERIFY || addressing_->runtime().target!=t.logicalICIndex) addressing_->runtime().record(DriverState::VERIFY,"Normal DMX; physical confirmation required",&t);
}
