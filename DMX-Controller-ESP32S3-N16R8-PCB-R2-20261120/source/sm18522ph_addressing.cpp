#include "sm18522ph_addressing.h"
#include "sm18522ph_protocol.h"
#include "lan_controller.h"
#include <cstring>

void Sm18522phAddressing::begin(Sm18522phSettingsStore &settings) {
  line_.begin();
  settings_ = &settings;
  Sm18522phConfig loaded;
  const auto result = settings.load(loaded);
  configSaved_ = result == Sm18522phSettingsStore::LoadResult::Loaded && loaded.valid();
  config_ = configSaved_ ? loaded : Sm18522phConfig{};
  message_ = configSaved_ ? "Konfigurasi dimuat. Tidak ada penulisan saat boot." :
                           "Menggunakan konfigurasi default. Belum disimpan.";
  if (configSaved_) Serial.println("Addressing settings loaded from NVS. No programming at boot.");
  else if (result == Sm18522phSettingsStore::LoadResult::Missing)
    Serial.println("Addressing settings: defaults, belum disimpan. No programming at boot.");
  else Serial.println("ERROR: settings NVS tidak tersedia/valid; menggunakan defaults, tanpa programming.");
}

bool Sm18522phAddressing::saveConfig() {
  if (!settings_ || !settings_->save(config_)) {
    message_ = "Gagal menyimpan konfigurasi. Penulisan alamat tidak dimulai.";
    Serial.println("ERROR: gagal menyimpan settings NVS. Tidak ada programming.");
    return false;
  }
  configSaved_ = true;
  message_ = "Konfigurasi tersimpan.";
  Serial.println("Addressing settings saved to NVS.");
  return true;
}

namespace {
bool number(const char *text, uint16_t &value) {
  if (!text || !*text) return false;
  uint32_t n = 0;
  for (; *text; ++text) {
    if (*text < '0' || *text > '9') return false;
    n = n * 10 + (*text - '0');
    if (n > 512) return false; // bound before any integer overflow
  }
  if (!n) return false;
  value = n;
  return true;
}
const char *stateName(AddressingState state) {
  switch (state) {
    case ADDR_IDLE: return "ADDR_IDLE";
    case ADDR_PREPARE: return "ADDR_PREPARE";
    case ADDR_SEND_INIT: return "ADDR_SEND_INIT";
    case ADDR_SET_CHANNEL_STEP: return "ADDR_SET_CHANNEL_STEP";
    case ADDR_ENABLE_AUTO_ADDRESS: return "ADDR_ENABLE_AUTO_ADDRESS";
    case ADDR_RUN: return "ADDR_RUN";
    case ADDR_VERIFY: return "ADDR_VERIFY";
    case ADDR_COMPLETE: return "ADDR_COMPLETE";
    case ADDR_ERROR: return "ADDR_ERROR";
  }
  return "UNKNOWN";
}
}

const char *Sm18522phAddressing::stateText() const { return stateName(state_); }

bool Sm18522phAddressing::setConfig(const Sm18522phConfig &candidate) {
  if (busy()) {
    message_ = "Proses masih berjalan. Konfigurasi belum dapat diubah.";
    return false;
  }
  if (!candidate.valid()) {
    message_ = "Konfigurasi tidak valid. Semua channel harus berada dalam CH001-512.";
    return false;
  }
  const bool same = candidate.fixtureCount == config_.fixtureCount &&
                    candidate.segmentsPerFixture == config_.segmentsPerFixture &&
                    candidate.channelsPerIC == config_.channelsPerIC &&
                    candidate.startAddress == config_.startAddress && candidate.output == config_.output && candidate.sameLayout(config_);
  if (!(same && configSaved_)) {
    if (!settings_ || !settings_->save(candidate)) {
      message_ = "Gagal menyimpan konfigurasi. Konfigurasi sebelumnya tetap digunakan.";
      return false;
    }
    config_ = candidate;
    configSaved_ = true;
  }
  message_ = "Konfigurasi tersimpan.";
  return true;
}

bool Sm18522phAddressing::usePersistedPatch(const Sm18522phConfig &candidate) {
  if (busy() || !candidate.valid()) return false;
  config_ = candidate;
  configSaved_ = true; // persisted by the universal store, not the legacy store
  message_ = "Rencana runtime dari Universe Patch tersimpan.";
  return true;
}

bool Sm18522phAddressing::useAddressJob(const AddressJob& job) {
  if (busy() || !validAddressJob(job)) return false;
  if (patch_) {
    const auto jobs=buildAddressJobs(*patch_,job.outputIndex);
    if(jobs.size()!=1 || !jobs[0].writable || jobs[0].targets.size()!=job.targets.size()) return false;
    for(size_t i=0;i<job.targets.size();++i) {
      const auto& a=jobs[0].targets[i]; const auto& b=job.targets[i];
      if(a.fixtureIndex!=b.fixtureIndex || a.segmentIndex!=b.segmentIndex ||
         a.logicalICIndex!=b.logicalICIndex || a.startChannel!=b.startChannel || a.endChannel!=b.endChannel ||
         a.fixtureProfileId!=b.fixtureProfileId || a.patchItemId!=b.patchItemId) return false;
    }
  }
  job_=job; jobReady_=true;
  // Legacy status fields only. The transport plan below uses targets directly.
  legacyJobConfig(job,config_); configSaved_=true;
  return true;
}
void Sm18522phAddressing::abortToNormal() {
  resumeAfterAbort_=true; line_.release();
  stopFromWeb();
  if (!busy()) { runtime_.record(DriverState::ABORTED,"Aborted; output cleared"); lan_.setEnabled(true); message_="ABORT selesai. Output dibersihkan; NORMAL_ARTNET menunggu paket baru."; }
}
bool Sm18522phAddressing::writeFromWeb() {
  if (busy()) {
    message_ = "Proses masih berjalan. Penulisan baru belum dapat dimulai.";
    return false;
  }
#if SM18522_ENABLE_ADDRESS_WRITE
  if (patch_) {
    if (!jobReady_) { message_="AddressJob dari Universe Patch diperlukan."; return false; }
    const auto current=job_;
    if(!useAddressJob(current)) {message_="Patch berubah; buat ulang AddressJob.";return false;}
  }
  return startTrial();
#else
  message_ = "Penulisan alamat tidak tersedia pada firmware ini.";
  return false;
#endif
}

bool Sm18522phAddressing::verifyFromWeb() {
  if (busy()) {
    message_ = "Proses masih berjalan. Verifikasi belum dapat dimulai.";
    return false;
  }
  return startVerify();
}

void Sm18522phAddressing::stopFromWeb() {
#if SM18522_ENABLE_ADDRESS_WRITE
  if (mode_ == SM18522_ADDRESSING) {
    trialAbortRequested_ = true;
    trial_->cancel();
    message_ = "Penghentian diminta. Menunggu pemulihan DMX; alamat yang tertulis tidak dibatalkan.";
    return;
  }
#endif
  abort();
}

void Sm18522phAddressing::printStatus() {
  Serial.println("IC Type : SM18522PH");
  Serial.printf("Start Address : %u\nChannels / IC : %u\nSegments/Fixture : %u\nFixtures : %u\n",
                config_.startAddress, config_.channelsPerIC,
                config_.segmentsPerFixture, config_.fixtureCount);
  Serial.printf("Total IC : %lu\nTotal DMX Channels: %lu\nDMX Output : %u\n",
                static_cast<unsigned long>(config_.totalIC()),
                static_cast<unsigned long>(config_.totalChannels()), config_.output + 1);
  Serial.printf("Controller Mode : %s\nState : %s\n",
                mode_ == NORMAL_ARTNET ? "NORMAL_ARTNET" :
                mode_ == SM18522_VERIFY ? "SM18522_VERIFY" : "SM18522_ADDRESSING",
                stateName(state_));
  Serial.printf("Configuration : %s\n", configSaved_ ? "saved in NVS" : "not saved / defaults");
  Serial.println("Programming at boot : disabled (browser only; Serial write disabled)");
#if SM18522_ENABLE_ADDRESS_WRITE
  Serial.println("Sequential addressing : available (RGBW, configured fixture count)");
#else
  Serial.println("Sequential addressing : disabled in this build");
#endif
}

bool Sm18522phAddressing::handleCommand(const char *line) {
  char copy[64];
  if (strlen(line) >= sizeof(copy)) return false; // serial parser already bounds input
  strcpy(copy, line);
  char *context = nullptr;
  char *op = strtok_r(copy, " \t", &context);
  if (!op) return false;
  char *sub = strtok_r(nullptr, " \t", &context);
  char *arg = strtok_r(nullptr, " \t", &context);
  char *extra = strtok_r(nullptr, " \t", &context);
  if (!strcmp(op, "addr") && sub &&
      (!strcmp(sub, "write") || (!strcmp(sub, "trial") && arg && !strcmp(arg, "write")))) {
    Serial.println("ERROR: penulisan alamat via Serial dinonaktifkan. Gunakan browser.");
    return true;
  }
  if (strcmp(op, "addr")) {
    if (!busy()) return false;
    if (!sub && (!strcmp(op, "0") || !strcmp(op, "s") || !strcmp(op, "clear"))) {
#if SM18522_ENABLE_ADDRESS_WRITE
      if (mode_ == SM18522_ADDRESSING) {
        stopFromWeb();
        Serial.println("Addressing abort requested; menunggu restore + DMX OFF. Alamat tersimpan tidak di-undo.");
        return true; // no normal command can race the programming transport
      }
#endif
      abort();
      return false; // preserve existing OFF command + local-mode semantics
    }
    if (!sub && (!strcmp(op, "h") || !strcmp(op, "ip"))) return false;
    Serial.println("Addressing/verify busy. Gunakan addr status atau 0 untuk abort.");
    return true;
  }
  if (!sub || extra) {
    Serial.println("Usage: addr status|fixtures [n]|segments [n]|channels [n]|start [n]|output [1|2]|save|preview|write|verify");
    return true;
  }
  if (!strcmp(sub, "abort") && !arg) { abortToNormal(); return true; }
  if (!strcmp(sub, "status") && !arg) { printStatus(); return true; }
  if (busy()) {
    Serial.println("Addressing/verify busy. Konfigurasi dikunci sampai selesai/abort.");
    return true;
  }
  if (!strcmp(sub, "save") && !arg) { saveConfig(); return true; }
  if (!strcmp(sub, "preview") && !arg) {
    for (uint32_t ic = 0; ic < config_.totalIC(); ++ic) {
      uint32_t first = config_.startAddress + ic * config_.channelsPerIC;
      Serial.printf("IC%03lu -> CH%03lu-%03lu\n", static_cast<unsigned long>(ic + 1),
                    static_cast<unsigned long>(first),
                    static_cast<unsigned long>(first + config_.channelsPerIC - 1));
    }
    return true;
  }
  if (!strcmp(sub, "verify") && !arg) { startVerify(); return true; }
  Sm18522phConfig candidate = config_;
  uint16_t *field = nullptr;
  if (!strcmp(sub, "fixtures")) field = &candidate.fixtureCount;
  else if (!strcmp(sub, "segments")) field = &candidate.segmentsPerFixture;
  else if (!strcmp(sub, "channels")) field = &candidate.channelsPerIC;
  else if (!strcmp(sub, "start")) field = &candidate.startAddress;
  const bool output = !strcmp(sub, "output");
  if (!field && !output) { Serial.println("ERROR: invalid addr command/arguments."); return true; }
  if (!arg) { printStatus(); return true; }
  uint16_t value;
  if (!number(arg, value) || (output && value > 2)) {
    Serial.println("ERROR: nilai addr tidak valid; konfigurasi tidak berubah.");
    return true;
  }
  if (candidate.mixed() && (field == &candidate.fixtureCount || field == &candidate.segmentsPerFixture)) {
    Serial.println("ERROR: mixed fixture layout; edit sizes/segments through the browser.");
    return true;
  }
  if (output) candidate.output = value - 1;
  else *field = value;
  if (!candidate.valid()) {
    Serial.println("ERROR: range harus muat CH001-512 pada satu output; konfigurasi tidak berubah.");
    return true;
  }
  const bool same = candidate.fixtureCount == config_.fixtureCount &&
                    candidate.segmentsPerFixture == config_.segmentsPerFixture &&
                    candidate.channelsPerIC == config_.channelsPerIC &&
                    candidate.startAddress == config_.startAddress && candidate.output == config_.output && candidate.sameLayout(config_);
  if (!(same && configSaved_)) {
    if (settings_ && !settings_->save(candidate)) {
      Serial.println("ERROR: gagal menyimpan settings NVS; konfigurasi tidak berubah.");
      return true;
    }
    config_ = candidate;
    configSaved_ = settings_ != nullptr;
  }
  printStatus();
  return true;
}

bool Sm18522phAddressing::startVerify() {
  if (patch_) {
    if (jobReady_) {
      const auto selected=job_;
      if(!useAddressJob(selected)) {message_="Job berubah; buat ulang Verify dari patch.";return false;}
    } else {
      auto jobs=buildAddressJobs(*patch_,patch_->activeOutput);
      if(jobs.size()!=1 || !useAddressJob(jobs[0])) {message_="Gunakan Verify AddressJob dari web untuk patch ini.";return false;}
    }
  }
  if (!config_.valid()) {
    state_ = ADDR_ERROR;
    message_ = "Verifikasi gagal: konfigurasi tidak valid.";
    Serial.println("ERROR: invalid verify geometry.");
    return false;
  }
  lan_.setEnabled(false); // existing receiver continues draining UDP, no ArtDmx applied
  dmx_.clear(); // both outputs; wait for previous in-flight normal DMX to drain
  mode_ = SM18522_VERIFY;
  state_ = ADDR_PREPARE;
  since_ = millis();
  ic_ = 0;
  on_ = false;
  message_ = "Verifikasi dimulai. Amati setiap segmen lampu; output lain OFF.";
  Serial.printf("SM18522_VERIFY DMX%u: normal DMX only; output lain OFF. 0 = abort.\n", config_.output + 1);
  return true;
}

void Sm18522phAddressing::showIC(uint32_t now) {
  uint8_t frame[DMX_PACKET_SIZE] = {};
  const uint16_t first = jobReady_ ? job_.targets[ic_].startChannel : config_.startAddress + ic_ * config_.channelsPerIC;
  const uint16_t width = jobReady_ ? job_.targets[ic_].endChannel-first+1 : config_.channelsPerIC;
  memset(frame + first, 255, width);
  dmx_.replaceFrame(frame, config_.output);
  Serial.printf("Testing IC%03lu CH%03u-%03u\n", static_cast<unsigned long>(ic_ + 1),
                first, first + config_.channelsPerIC - 1);
  on_ = true;
  since_ = now;
}

void Sm18522phAddressing::complete(uint32_t now) {
  dmx_.clear();
  state_ = ADDR_COMPLETE;
  message_ = "Tes segmen selesai. Menunggu stabilisasi DMX.";
  since_ = now;
}

void Sm18522phAddressing::abort() {
  line_.release();
  if(runtime_.state==DriverState::VERIFY) runtime_.record(DriverState::ABORTED,"Verify stopped; no confirmation saved");
  dmx_.clear();
  lan_.setEnabled(false);
  mode_ = NORMAL_ARTNET;
  state_ = ADDR_IDLE;
  message_ = "Proses dihentikan. Semua output OFF; Art-Net belum diaktifkan kembali.";
  Serial.println("Proses dihentikan; output OFF. Ketik net untuk kembali menerima Art-Net.");
}

void Sm18522phAddressing::update(uint32_t now) {
  line_.update(now);
  if (!busy()) return;
#if SM18522_ENABLE_ADDRESS_WRITE
  if (mode_ == SM18522_ADDRESSING) { updateTrial(); return; }
#endif
  switch (state_) {
    case ADDR_PREPARE:
      if (now - since_ < STABILIZE_MS) return;
      if (mode_ == SM18522_VERIFY) { state_ = ADDR_VERIFY; showIC(now); }
      else {
        dmx_.clear(); state_ = ADDR_ERROR; since_ = now;
        message_ = "Proses gagal: mode tidak valid. Output OFF.";
      }
      break;
    case ADDR_VERIFY:
      if (now - since_ < VERIFY_PHASE_MS) return;
      if (on_) { dmx_.clear(config_.output); on_ = false; since_ = now; }
      else if (++ic_ < (jobReady_ ? job_.targets.size() : config_.totalIC())) showIC(now);
      else complete(now);
      break;
    case ADDR_COMPLETE:
    case ADDR_ERROR:
      if (now - since_ < STABILIZE_MS) return;
      dmx_.clear();
      mode_ = NORMAL_ARTNET;
      if (lan_.setEnabled(true)) {
        message_ = "Verifikasi selesai; Art-Net aktif. Hasil lampu perlu diperiksa secara visual.";
        Serial.println("Verify selesai; NORMAL_ARTNET. Hasil lampu harus diamati manual.");
      } else {
        message_ = "Verifikasi selesai; LAN belum siap. Output tetap OFF.";
        Serial.println("Verify selesai; NORMAL_ARTNET, LAN tidak siap, output tetap OFF.");
      }
      break;
    // Reserved programming stages have no transport implementation. Fail closed.
    case ADDR_SEND_INIT:
    case ADDR_SET_CHANNEL_STEP:
    case ADDR_ENABLE_AUTO_ADDRESS:
    case ADDR_RUN:
    default:
      dmx_.clear();
      state_ = ADDR_ERROR;
      since_ = now;
      message_ = "Proses gagal: tahap protokol tidak tersedia. Output OFF.";
      Serial.println(Sm18522phProtocol::NOT_IMPLEMENTED);
      break;
  }
}

#if SM18522_ENABLE_ADDRESS_WRITE
bool Sm18522phAddressing::startTrial() {
  if (!trial_ || !config_.valid() || config_.channelsPerIC != 4) {
    message_ = "Penulisan gagal: transport harus siap dan konfigurasi harus RGBW 4 channel per IC.";
    Serial.println("ERROR: addressing memerlukan transport siap dan RGBW 4 channels/IC dalam CH1-512.");
    return false;
  }
  // Persist the selected plan before taking ownership. Boot only reloads it.
  if (!configSaved_ && !saveConfig()) return false;
  if (jobReady_ && !validAddressJob(job_)) return false;
  Sm18522phTrialWaveform::Plan plan(
      jobReady_ ? job_.targets.front().startChannel : config_.startAddress,
      jobReady_ ? job_.targets.size() : config_.totalIC(),
      jobReady_ ? job_.channelsPerIC : config_.channelsPerIC);
  const uint8_t writeOutput=jobReady_?job_.outputIndex:config_.output;
  runtime_.estimated=false; txObserved_=false; resumeAfterAbort_=false;
  runtime_.record(DriverState::PREPARE,"Validated ordered AddressJob");
  line_.release();
  runtime_.record(DriverState::STOP_ARTNET,"Pause DMX application; Ethernet remains active");
  // This loop task also owns LAN and local command processing. They cannot
  // apply another frame after this point until TX acknowledges restoration.
  lan_.setEnabled(false);
  dmx_.clear();
  runtime_.record(DriverState::CLEAR_DMX,"Blackout requested; TX task acknowledges before RMT");
  if (!trial_->request(plan, writeOutput)) {
    line_.release(); runtime_.record(DriverState::ERROR,"Transport request rejected");
    if (jobReady_) lan_.setEnabled(true);
    message_ = "Penulisan gagal: transport belum siap. Output OFF.";
    Serial.println("ERROR: transport addressing belum idle. Output OFF; ketik net untuk Art-Net.");
    return false;
  }
  runtime_.record(DriverState::ENTER_PROGRAM_MODE,"Queued; no address-line pulse");
  mode_ = SM18522_ADDRESSING;
  state_ = ADDR_PREPARE;
  trialFinishing_ = trialFaultReported_ = trialAbortRequested_ = false;
  message_ = "Penulisan alamat dimulai dari browser. Art-Net ditahan sampai proses selesai.";
  Serial.printf("Sequential write DMX%u: %lu IC, start %u, step 4. 0 = abort.\n",
                config_.output + 1, static_cast<unsigned long>(config_.totalIC()), config_.startAddress);
  Serial.println("Browser-triggered addressing; tidak ada write pada boot. Hasil lampu diperiksa dengan addr verify.");
  return true;
}

void Sm18522phAddressing::updateTrial() {
  using Status = Sm18522phTrialTransport::Status;
  const Status s = trial_->status();
  if (s == Status::RestoreFailed) {
    state_ = ADDR_ERROR;
    message_ = "Pemulihan DMX gagal. Art-Net tetap diblokir; reset controller diperlukan.";
    line_.release();
    if (!trialFaultReported_) {
      runtime_.record(DriverState::ERROR,"UART restore failed; fail-closed, reset required");
      trialFaultReported_ = true;
      Serial.println("ERROR: restore DMX gagal. Art-Net tetap diblokir; reset controller diperlukan.");
    }
    return;
  }
  if (trialFinishing_) {
    if (s != Status::Idle) return; // TX task acknowledges ownership release
    dmx_.clear(); line_.release();
    mode_ = NORMAL_ARTNET;
    runtime_.estimated=false;
    if (trialResult_ == Status::Complete && !trialAbortRequested_) {
      state_ = ADDR_COMPLETE;
      runtime_.record(DriverState::COMPLETE,"ADDRESS WRITE COMPLETE; not verified");
      lan_.setEnabled(true);
      message_ = "Urutan alamat terkirim dan DMX dipulihkan. Verifikasi respons lampu sebelum digunakan.";
      Serial.println("Address sequence terkirim; DMX normal dipulihkan. Periksa respons lampu dengan addr verify.");
      Serial.println("Gunakan addr verify, lalu power-cycle lampu dan verify lagi.");
    } else {
      state_ = trialResult_ == Status::Aborted || trialAbortRequested_ ? ADDR_IDLE : ADDR_ERROR;
      runtime_.record(state_==ADDR_IDLE?DriverState::ABORTED:DriverState::ERROR,"Waveform stopped; UART restored; blackout acknowledged");
      if (jobReady_ || resumeAfterAbort_) lan_.setEnabled(true);
      message_ = state_ == ADDR_IDLE ? "Penulisan dihentikan. Output OFF; alamat yang tertulis tidak dibatalkan." :
                                     "Penulisan gagal. Pemulihan selesai dan output OFF.";
      Serial.println("Addressing dihentikan/gagal; restore selesai, output OFF. Ketik net untuk Art-Net.");
    }
    return;
  }
  if (s == Status::Transmitting) {
    // Existing RMT is one atomic batch. This is a bounded time estimate only;
    // there is no per-IC acknowledgment and network polling may skip records.
    using namespace Sm18522phProtocol::RecoveredSequentialCandidate;
    if (!txObserved_) { txObserved_=true; txObservedAt_=millis(); runtime_.record(DriverState::SEND_HEADER,"RMT batch started; target progress is estimated"); }
    const uint64_t elapsed=uint64_t(uint32_t(millis()-txObservedAt_))*1000;
    const uint32_t headerUs=HEADER_BREAK_ARGUMENT_US+HEADER_MAB_ARGUMENT_US+sizeof(HEADER)*11*BIT_US;
    if (jobReady_ && elapsed>=headerUs) {
      size_t target=(elapsed-headerUs)/(NON_RDM_MIN_EOP_GAP_US+RECORD_MAB_ARGUMENT_US+4*11*BIT_US);
      if(target>=job_.targets.size()) target=job_.targets.size()-1;
      runtime_.estimated=true;
      if(runtime_.state!=DriverState::WRITE_TARGET || runtime_.target!=job_.targets[target].logicalICIndex)
        runtime_.record(DriverState::WRITE_TARGET,"Estimated RMT target; no IC readback",&job_.targets[target]);
    }
  }
  if (s==Status::PostWriteIdle && runtime_.state!=DriverState::FINISH_PROGRAM) {
    runtime_.estimated=false; runtime_.record(DriverState::FINISH_PROGRAM,"RMT batch finished; preserving post-write quiet interval");
  }
  if ((s==Status::Restoring || s==Status::Stabilizing) && runtime_.state!=DriverState::RESTORE_DMX) {
    line_.release(); runtime_.estimated=false; runtime_.record(DriverState::RESTORE_DMX,"Restore UART and wait for blackout acknowledgment");
  }
  if (s == Status::Transmitting || s == Status::PostWriteIdle) state_ = ADDR_RUN;
  else if (s == Status::Restoring || s == Status::Stabilizing) state_ = ADDR_COMPLETE;
  if (s == Status::Complete || s == Status::Aborted || s == Status::Error) {
    trialResult_ = s;
    trialFinishing_ = true;
    trial_->release();
  }
}
#endif
