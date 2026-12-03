#include <algorithm>
#include <cstring>
#include <set>

#include "web_controller.h"
namespace {
std::string str(const WebForm& f, const char* key) {
  const char* v = f.get(key);
  return v ? v : "";
}
bool num(const WebForm& f, const char* key, uint32_t lo, uint32_t hi,
         uint32_t& v) {
  return WebForm::number(f.get(key), lo, hi, v);
}
std::vector<std::string> split(const std::string& v) {
  std::vector<std::string> out;
  if (v.empty()) return out;
  size_t start = 0;
  for (;;) {
    size_t end = v.find(',', start);
    out.push_back(
        v.substr(start, end == std::string::npos ? end : end - start));
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return out;
}
std::string newId(const UniversalConfig& c, const char* prefix) {
  unsigned n = c.revision;
  for (;;) {
    auto id = std::string(prefix) + std::to_string(n++);
    bool used = findFixture(c, id) || findIC(c, id);
    for (const auto& p : c.patch) used = used || p.id == id;
    if (!used) return id;
  }
}
}  // namespace
bool WebController::universalDispatch(const WebForm& form) {
  const char* path = request_.path;
  if (strncmp(path, "/api/fixture/", 13) && strncmp(path, "/api/patch/", 11) &&
      strncmp(path, "/api/ic/", 8) && strcmp(path, "/api/output") &&
      strncmp(path, "/api/address/", 13) && strcmp(path, "/api/test"))
    return false;
  auto fail = [&](int code, const char* msg) {
    message(code, msg);
    return true;
  };
  uint32_t revision;
  if (!num(form, "revision", 1, 0xffffffffu, revision) ||
      revision != universal_->config().revision)
    return fail(409,
                "Patch/library berubah. Muat ulang sebelum mengirim perintah.");
  if (tests_.patchTestActive() && strcmp(path, "/api/test") &&
      strcmp(path, "/api/address/verify") &&
      strcmp(path, "/api/address/result"))
    return fail(409,
                "Tes aktif. Tekan Semua OFF sebelum mengubah konfigurasi atau "
                "menulis alamat.");
  if (!strcmp(path, "/api/address/write")) {
    uint32_t output;
    if (form.count() != (form.get("unixTime") ? 5 : 4) ||
        !num(form, "output", 0, 1, output) || str(form, "confirm") != "YES")
      return fail(400, "Konfirmasi WRITE ADDRESS diperlukan.");
    if (networkPending() || !universal_->saved())
      return fail(409,
                  "Simpan konfigurasi dan terapkan jaringan sebelum WRITE.");
    const auto jobs = buildAddressJobs(universal_->config(), output);
    const std::string ic = str(form, "ic");
    auto job = std::find_if(jobs.begin(), jobs.end(), [&](const AddressJob& j) {
      return j.icProfileId == ic;
    });
    if (job == jobs.end() || !job->writable)
      return fail(409, job == jobs.end()
                           ? "Job tidak ditemukan / patch overflow."
                           : job->reason.c_str());
    const auto* profile = findIC(universal_->config(), ic);
    if (!profile ||
        (profile->writeAddressStatus != SupportStatus::SUPPORTED &&
         profile->writeAddressStatus != SupportStatus::EXPERIMENTAL))
      return fail(409, "Writer tidak tersedia.");
    SM18522PHAddressDriver driver(addressing_);
    if (profile->driverId != driver.id() || !driver.supportsWrite())
      return fail(409, "Driver belum diimplementasikan.");
    rotateToken();
    tests_.cancelTimedTest();
    uint32_t epoch = 0;
    if (form.get("unixTime") && !num(form, "unixTime", 0, 0xffffffffu, epoch))
      return fail(400, "Timestamp tidak valid.");
    if (!beginUniversalWrite(*job, epoch))
      return fail(503,
                  "Gagal menyiapkan job atau menyimpan status. Tidak ditandai "
                  "ADDRESSED.");
    return fail(200,
                "Experimental sequential write dimulai satu kali. Tunggu "
                "restore UART lalu verify lampu.");
  }
  if (!strcmp(path, "/api/address/verify")) {
    uint32_t output, action, delay;
    if (form.count() != 5 || !num(form, "output", 0, 1, output) ||
        !num(form, "action", 0, 4, action) ||
        !num(form, "delay", 100, 60000, delay))
      return fail(400, "Parameter verify tidak valid.");
    const auto ic = str(form, "ic");
    if (action == 0 || action == 3) {
      auto jobs = buildAddressJobs(universal_->config(), output);
      auto job = std::find_if(
          jobs.begin(), jobs.end(),
          [&](const AddressJob& j) { return j.icProfileId == ic; });
      if (job == jobs.end() || !tests_.startJobVerify(*job, action == 3, delay))
        return fail(409, "Job kosong, overflow atau tidak tersedia.");
      verifyOutput_ = output;
      verifyHash_ = patchHash(universal_->config(), output);
      verifyIC_ = ic;
    } else {
      if (verifyHash_.empty() || verifyOutput_ != output || verifyIC_ != ic ||
          verifyHash_ != patchHash(universal_->config(), output))
        return fail(409, "Sesi verify berubah; mulai ulang.");
      if (action == 4)
        tests_.stopJobVerify();
      else if (!tests_.stepJobVerify(action == 1 ? -1 : 1))
        return fail(409, "Batas target atau tes sudah berhenti.");
    }
    return fail(
        200,
        "Verify dari AddressJob. Amati segmen fisik lalu konfirmasi hasil.");
  }
  if (!strcmp(path, "/api/address/result")) {
    uint32_t output, pass, epoch;
    if (form.count() != 5 || !num(form, "output", 0, 1, output) ||
        !num(form, "pass", 0, 1, pass) ||
        !num(form, "unixTime", 0, 0xffffffffu, epoch))
      return fail(400, "Hasil verify tidak valid.");
    const auto ic = str(form, "ic");
    const auto hash = patchHash(universal_->config(), output);
    if (verifyHash_.empty() || verifyHash_ != hash || verifyOutput_ != output ||
        verifyIC_ != ic || !tests_.jobVerifyTarget())
      return fail(409, "Jalankan Verify pada job ini dahulu.");
    auto c = universal_->config();
    auto& record = c.addressRecords[output];
    if (pass && (!tests_.jobVerifyReviewed() || !record.writeCompleted ||
                 record.patchHash != hash || record.icProfileId != ic))
      return fail(409,
                  "YES memerlukan semua target diperiksa dan address write "
                  "selesai untuk patch ini.");
    tests_.stopJobVerify();
    record.status = pass ? AddressStatus::VERIFIED : AddressStatus::FAILED;
    record.lastVerifyTime = epoch;
    if (!pass && record.patchHash != hash) {
      record.writeCompleted = false;
      record.patchHash = hash;
      record.icProfileId = ic;
    }
    if (!universal_->commit(c))
      return fail(503, "Hasil belum tersimpan; ulangi konfirmasi.");
    addressing_.runtime().record(
        DriverState::IDLE,
        pass ? "Technician confirmed VERIFIED" : "Technician confirmed FAILED");
    verifyHash_.clear();
    tests_.cancelTimedTest();
    rotateToken();
    return fail(200, pass ? "VERIFIED berdasarkan konfirmasi teknisi."
                          : "FAILED: urutan fisik tidak sesuai patch.");
  }
  if (!strcmp(path, "/api/test")) {
    uint32_t mode, output, fixture, segment, delay;
    if (form.count() != 6 || !num(form, "mode", 0, 5, mode) ||
        !num(form, "output", 0, 1, output) ||
        !num(form, "fixture", 1, 512, fixture) ||
        !num(form, "segment", 1, 512, segment) ||
        !num(form, "delay", 100, 60000, delay))
      return fail(400, "Parameter tes tidak valid.");
    if (!tests_.startPatchTest(mode, output, fixture, segment, delay))
      return fail(
          409, "Fixture/segmen tidak ditemukan, patch kosong, atau overflow.");
    return fail(200,
                "Tes DMX normal berjalan dari Universe Patch. Amati lampu; "
                "alamat tidak ditulis.");
  }
  UniversalConfig c = universal_->config();
  std::string id = str(form, "id");
  if (!strcmp(path, "/api/fixture/save")) {
    uint32_t mode, channels, segments, length, enabled;
    if (form.count() != (form.get("lightType") ? 12 : 11) ||
        !num(form, "mode", 0, 6, mode) ||
        !num(form, "channels", 1, 32, channels) ||
        !num(form, "segments", 1, 512, segments) ||
        !num(form, "length", 0, 65535, length) ||
        !num(form, "enabled", 0, 1, enabled))
      return fail(400, "Field fixture tidak lengkap/valid.");
    FixtureProfile f;
    f.id = id.empty() ? newId(c, "f-") : id;
    f.name = str(form, "name");
    f.icProfileId = str(form, "ic");
    f.colorMode = ColorMode(mode);
    f.channelsPerSegment = channels;
    f.segmentCount = segments;
    f.lengthMm = length;
    f.enabled = enabled;
    f.notes = str(form, "notes");
    const auto* previous = findFixture(c, f.id);
    f.lightType = form.get("lightType") ? str(form, "lightType")
                  : previous            ? previous->lightType
                                        : "Other";
    f.channelOrder = split(str(form, "order"));
    auto it =
        std::find_if(c.fixtures.begin(), c.fixtures.end(),
                     [&](const FixtureProfile& v) { return v.id == f.id; });
    if (!id.empty() && it == c.fixtures.end())
      return fail(404, "Fixture tidak ditemukan.");
    if (it == c.fixtures.end())
      c.fixtures.push_back(f);
    else
      *it = f;
  } else if (!strcmp(path, "/api/fixture/delete") ||
             !strcmp(path, "/api/fixture/duplicate")) {
    if (form.count() != 2) return fail(400, "Argumen tidak valid.");
    auto it = std::find_if(c.fixtures.begin(), c.fixtures.end(),
                           [&](const FixtureProfile& v) { return v.id == id; });
    if (it == c.fixtures.end()) return fail(404, "Fixture tidak ditemukan.");
    if (!strcmp(path, "/api/fixture/delete")) {
      if (fixtureUsed(c, id))
        return fail(409,
                    "Fixture masih dipakai patch (termasuk disabled). Hapus "
                    "patch dahulu.");
      c.fixtures.erase(it);
    } else {
      auto copy = *it;
      copy.id = newId(c, "f-");
      copy.name = copy.name.substr(0, 57) + " (copy)";
      c.fixtures.push_back(copy);
    }
  } else if (!strcmp(path, "/api/ic/save")) {
    uint32_t rgb, rgbw, rgbww, cct, method, standard;
    if (form.count() != 11 || !num(form, "rgb", 0, 1, rgb) ||
        !num(form, "rgbw", 0, 1, rgbw) || !num(form, "rgbww", 0, 1, rgbww) ||
        !num(form, "cct", 0, 1, cct) || !num(form, "method", 0, 6, method) ||
        !num(form, "standard", 0, 1, standard))
      return fail(400, "Field IC tidak valid.");
    ICProfile ic;
    ic.id = id.empty() ? newId(c, "ic-") : id;
    ic.model = str(form, "model");
    ic.manufacturer = str(form, "manufacturer");
    ic.protocol = str(form, "protocol");
    ic.driverId = "external";
    ic.addressMethod = AddressMethod(method);
    ic.supportsRGB = rgb;
    ic.supportsRGBW = rgbw;
    ic.supportsRGBWW = rgbww;
    ic.supportsRGBCCT = cct;
    if (standard) {
      ic.playbackStatus = ic.verifyStatus = SupportStatus::SUPPORTED;
      ic.protocol = "DMX512 (user declared)";
    }
    auto it = std::find_if(c.customICs.begin(), c.customICs.end(),
                           [&](const ICProfile& v) { return v.id == ic.id; });
    if (!id.empty() && it == c.customICs.end())
      return fail(409, "Built-in IC read-only / IC tidak ditemukan.");
    if (it == c.customICs.end())
      c.customICs.push_back(ic);
    else
      *it = ic;
  } else if (!strcmp(path, "/api/ic/delete")) {
    if (form.count() != 2) return fail(400, "Argumen tidak valid.");
    for (const auto& f : c.fixtures)
      if (f.icProfileId == id)
        return fail(409, "IC masih dipakai Fixture Library.");
    auto it = std::find_if(c.customICs.begin(), c.customICs.end(),
                           [&](const ICProfile& v) { return v.id == id; });
    if (it == c.customICs.end())
      return fail(409, "Built-in IC read-only / IC tidak ditemukan.");
    c.customICs.erase(it);
  } else if (!strcmp(path, "/api/output")) {
    uint32_t output;
    if (form.count() != 2 || !num(form, "output", 0, 1, output))
      return fail(400, "Output tidak valid.");
    c.activeOutput = output;
  } else if (!strcmp(path, "/api/patch/add")) {
    uint32_t output, qty;
    if (form.count() != unsigned(4 + bool(form.get("location")) +
                                 bool(form.get("notes"))) ||
        !num(form, "output", 0, 1, output) ||
        !num(form, "quantity", 1, 128, qty))
      return fail(400, "Patch tidak valid.");
    PatchItem p;
    p.id = newId(c, "p-");
    p.fixtureProfileId = str(form, "fixture");
    p.quantity = qty;
    p.location = str(form, "location");
    p.notes = str(form, "notes");
    p.outputIndex = p.universe = output;
    p.sequence = 65535;
    c.patch.push_back(p);
  } else if (!strcmp(path, "/api/patch/split")) {
    if (form.count() != 2) return fail(400, "Argumen tidak valid.");
    auto it = std::find_if(c.patch.begin(), c.patch.end(),
                           [&](const PatchItem& p) { return p.id == id; });
    if (it == c.patch.end()) return fail(404, "Patch tidak ditemukan.");
    const auto original = *it;
    if (c.patch.size() + original.quantity - 1 > MAX_PATCH_ITEMS)
      return fail(
          400, "Maksimum 128 grup patch. Kurangi quantity sebelum memisahkan.");
    auto pos = size_t(it - c.patch.begin());
    c.patch[pos].quantity = 1;
    for (unsigned n = 1; n < original.quantity; ++n) {
      auto copy = original;
      copy.quantity = 1;
      copy.id = newId(c, "p-");
      c.patch.insert(c.patch.begin() + pos + n, copy);
    }
    for (size_t n = 0; n < c.patch.size(); ++n) c.patch[n].sequence = n;
  } else if (!strcmp(path, "/api/patch/repatch")) {
    uint32_t output, start;
    if (form.count() != 3 || !num(form, "output", 0, 1, output) ||
        !num(form, "start", 1, 512, start))
      return fail(400, "Kanal awal harus CH1-512.");
    c.startChannel[output] = start;
  } else if (!strcmp(path, "/api/patch/order")) {
    uint32_t output;
    if (form.count() != 3 || !num(form, "output", 0, 1, output))
      return fail(400, "Output tidak valid.");
    auto ids = split(str(form, "ids"));
    std::set<std::string> seen;
    unsigned expected = 0;
    for (const auto& p : c.patch)
      if (p.outputIndex == output) ++expected;
    if (ids.size() != expected)
      return fail(400, "Daftar urutan tidak lengkap.");
    for (unsigned i = 0; i < ids.size(); ++i) {
      auto it =
          std::find_if(c.patch.begin(), c.patch.end(), [&](const PatchItem& p) {
            return p.outputIndex == output && p.id == ids[i];
          });
      if (it == c.patch.end() || !seen.insert(ids[i]).second)
        return fail(400, "Urutan tidak valid.");
      it->sequence = i;
    }
  } else if (!strcmp(path, "/api/patch/update") ||
             !strcmp(path, "/api/patch/remove") ||
             !strcmp(path, "/api/patch/move")) {
    auto it = std::find_if(c.patch.begin(), c.patch.end(),
                           [&](const PatchItem& p) { return p.id == id; });
    if (it == c.patch.end()) return fail(404, "Patch tidak ditemukan.");
    if (!strcmp(path, "/api/patch/remove")) {
      if (form.count() != 2) return fail(400, "Argumen tidak valid.");
      c.patch.erase(it);
    } else if (!strcmp(path, "/api/patch/update")) {
      uint32_t qty, enabled;
      if (form.count() != unsigned(4 + bool(form.get("location")) +
                                   bool(form.get("notes"))) ||
          !num(form, "quantity", 1, 128, qty) ||
          !num(form, "enabled", 0, 1, enabled))
        return fail(400, "Quantity/enabled tidak valid.");
      if (form.get("location")) it->location = str(form, "location");
      if (form.get("notes")) it->notes = str(form, "notes");
      it->quantity = qty;
      it->enabled = enabled;
    } else {
      uint32_t direction;
      if (form.count() != 3 || !num(form, "direction", 0, 1, direction))
        return fail(400, "Arah tidak valid.");
      auto next = direction               ? it + 1
                  : it == c.patch.begin() ? c.patch.end()
                                          : it - 1;
      if (next == c.patch.end() || next->outputIndex != it->outputIndex)
        return fail(400, "Sudah berada di batas urutan.");
      std::swap(it->sequence, next->sequence);
    }
  } else
    return fail(404, "Perintah universal tidak ditemukan.");
  if (!universal_->commit(std::move(c)))
    return fail(400, universal_->message().c_str());
  tests_.cancelTimedTest();
  // A metadata/patch save must not take over an active Art-Net receiver.
  // Stop only a local scene whose cached targets may now be stale.
  if (!lan_.enabled()) addressing_.stopFromWeb();
  rotateToken();
  return fail(200, universal_->message().c_str());
}

bool WebController::beginUniversalWrite(const AddressJob& job,
                                        uint32_t unixTime) {
  if (!universal_ || !universal_->saved() || addressing_.busy() ||
      !validAddressJob(job))
    return false;
  auto c = universal_->config();
  auto& record = c.addressRecords[job.outputIndex];
  record.status = AddressStatus::FAILED;
  record.writeCompleted = false;
  record.patchHash = patchHash(c, job.outputIndex);
  record.icProfileId = job.icProfileId;
  // Persist an incomplete attempt BEFORE any waveform: power loss cannot retain
  // VERIFIED.
  if (!universal_->commit(c)) return false;
  addressStorageError_.clear();
  verifyHash_.clear();
  tests_.cancelTimedTest();
  SM18522PHAddressDriver driver(addressing_);
  if (!driver.begin() || !driver.writeSequential(job)) return false;
  addressPending_ = true;
  addressOutput_ = job.outputIndex;
  addressHash_ = record.patchHash;
  addressEpoch_ = unixTime;
  addressStarted_ = millis();
  return true;
}
void WebController::updateAddressRecord() {
  if (!universal_ || !addressPending_) return;
  if (addressing_.busy()) return;
  addressPending_ = false;
  auto c = universal_->config();
  auto& r = c.addressRecords[addressOutput_];
  if (addressing_.runtime().state == DriverState::COMPLETE &&
      patchHash(c, addressOutput_) == addressHash_) {
    r.status = AddressStatus::ADDRESSED;
    r.writeCompleted = true;
    r.lastAddressTime =
        addressEpoch_
            ? addressEpoch_ + uint32_t(millis() - addressStarted_) / 1000
            : 0;
    if (!universal_->commit(c))
      addressStorageError_ =
          "Waveform completed, but status save failed. Stored state remains "
          "FAILED; export configuration and check NVS.";
  }
}
std::string WebController::addressSessionJson() const {
  const auto* target = tests_.jobVerifyTarget();
  std::string out =
      "{\"runtime\":" + addressing_.runtime().json() +
      ",\"output\":" + std::to_string(addressOutput_) + ",\"totalTargets\":" +
      std::to_string(addressing_.addressJob().targets.size()) +
      ",\"storageError\":" + jsonQuote(addressStorageError_) +
      ",\"addressLineAvailable\":" +
      (addressing_.addressLineAvailable() ? "true" : "false") +
      ",\"verify\":{\"active\":" +
      (tests_.jobVerifyActive() ? "true" : "false") +
      ",\"reviewed\":" + (tests_.jobVerifyReviewed() ? "true" : "false") +
      ",\"output\":" + std::to_string(verifyOutput_) +
      ",\"ic\":" + jsonQuote(verifyIC_) +
      ",\"patchHash\":" + jsonQuote(verifyHash_) +
      ",\"count\":" + std::to_string(tests_.jobVerifyCount());
  if (target)
    out += ",\"fixture\":" + std::to_string(target->fixtureIndex) +
           ",\"segment\":" + std::to_string(target->segmentIndex) +
           ",\"targetIC\":" + std::to_string(target->logicalICIndex) +
           ",\"start\":" + std::to_string(target->startChannel) +
           ",\"end\":" + std::to_string(target->endChannel);
  return out + "}}";
}
