#include "sd_scene_store.h"
#include "scene_record_io.h"
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <LittleFS.h>
#include <limits>
#include "diagnostics_runtime.h"

#ifndef SM18522_ADDRESS_LINE_GPIO
#define SM18522_ADDRESS_LINE_GPIO -1
#endif
static_assert(SM18522_ADDRESS_LINE_GPIO != SCENE_SD_CS && SM18522_ADDRESS_LINE_GPIO != SCENE_SD_MISO &&
              SM18522_ADDRESS_LINE_GPIO != SCENE_SD_MOSI && SM18522_ADDRESS_LINE_GPIO != SCENE_SD_SCK,
              "Address-line output conflicts with microSD pins");
namespace {
SPIClass sdSpi(HSPI);
constexpr const char *ROOT = "/selva-scene-v2";
void path(char *out, const char *folder, unsigned id) {
  snprintf(out,80,"%s/%s/%02u.bin",ROOT,folder,id);
}
bool directory(const char *p) { return SD.exists(p) || SD.mkdir(p); }
bool occupied(const char *p) {
  char backup[96];snprintf(backup,sizeof(backup),"%s.bak",p);
  return SD.exists(p)||SD.exists(backup);
}
bool readObserved(bool sd, const char* /*path*/, bool okay, bool expected) {
  diagnostics.storage(sd,false,okay,expected,"Storage record read/CRC failed",millis());
  return okay;
}
}
bool SdSceneStore::mountCard() {
  pinMode(SCENE_SD_CS,OUTPUT); digitalWrite(SCENE_SD_CS,HIGH);
  sdSpi.begin(SCENE_SD_SCK,SCENE_SD_MISO,SCENE_SD_MOSI,SCENE_SD_CS);
  return SD.begin(SCENE_SD_CS,sdSpi,SCENE_SD_FREQUENCY,"/scene-sd",4,false) &&
         SD.cardType()!=CARD_NONE && directory(ROOT) &&
         directory("/selva-scene-v2/scenes") &&
         directory("/selva-scene-v2/playlists") &&
         directory("/selva-scene-v2/groups");
}
bool SdSceneStore::remountCard() {
  SD.end(); sdSpi.end(); digitalWrite(SCENE_SD_CS,HIGH); delay(25);
  if(mountCard()) return true;
  SD.end(); sdSpi.end(); digitalWrite(SCENE_SD_CS,HIGH);
  return false;
}
bool SdSceneStore::begin() {
  // Backend remains fixed until reboot: never silently switch stores after an I/O failure.
  if(sd_) return true;
  Serial.println("Scene storage: mounting internal LittleFS...");
  legacyReady_=legacy_.begin();
  Serial.printf("Scene storage: LittleFS mount %s; probing microSD...\n", legacyReady_ ? "OK" : "unavailable");
  // Dedicated SPI3/HSPI on S3. Retain the conservative SD adapter clock.
  if(mountCard()) {
    sd_=true; stats(); message_="microSD active; internal data retained"; return true;
  }
  SD.end();sdSpi.end();digitalWrite(SCENE_SD_CS,HIGH);
  Serial.println("Scene storage: microSD probe finished; using internal backend.");
  message_=legacyReady_ ? "microSD unavailable at boot; using internal LittleFS" : "microSD and internal storage unavailable; no automatic format";
  diagnostics.event(millis(),DiagnosticLevel::WARNING,"SD",message_);
  return legacyReady_;
}
bool SdSceneStore::initialize() { return !sd_ && legacy_.initialize(); }
bool SdSceneStore::saveSettings(const SceneSettings &s) {
  bool okay=legacy_.saveSettings(s);
  diagnostics.storage(false,true,okay,true,"Scene settings NVS save failed",millis());
  return okay;
}
void SdSceneStore::stats() { total_=SD.totalBytes();used_=SD.usedBytes(); }
bool SdSceneStore::result(bool ok, const char *failure) {
  diagnostics.storage(sd_,true,ok,true,failure ? failure : "Storage write/delete failed",millis());
  if(ok) {stats();message_="microSD active";}
  else message_=failure ? failure : "microSD I/O gagal; periksa kartu dan ruang kosong";
  return ok;
}
size_t SdSceneStore::usedBytes() const { return size_t(occupiedBytes()>SIZE_MAX ? SIZE_MAX:occupiedBytes()); }
size_t SdSceneStore::totalBytes() const { return size_t(capacityBytes()>SIZE_MAX ? SIZE_MAX:capacityBytes()); }
bool SdSceneStore::loadScene(uint8_t id,Scene &s) {
  if(!sd_) {char p[48];snprintf(p,sizeof(p),"/scenes/%02u.bin",id);bool expected=LittleFS.exists(p);return readObserved(false,p,legacy_.loadScene(id,s),expected);}
  if(id<1||id>64)return false;
  char p[80];path(p,"scenes",id);
  const uint64_t bit=uint64_t(1)<<(id-1);
  bool expected=occupied(p)||(knownSceneMask_&bit);
  bool okay=SceneRecord::read(SD,p,&s,sizeof(s))&&s.id==id&&validScene(s);
  if(okay)knownSceneMask_|=bit;
  return readObserved(true,p,okay,expected);
}
bool SdSceneStore::loadPreviousScene(uint8_t id,Scene &s) {
  if(!sd_||id<1||id>64)return false;
  char p[80],backup[96];path(p,"scenes",id);snprintf(backup,sizeof(backup),"%s.bak",p);
  bool expected=SD.exists(backup);
  return readObserved(true,backup,SceneRecord::readFile(SD,backup,&s,sizeof(s))&&s.id==id&&validScene(s),expected);
}
bool SdSceneStore::saveScene(const Scene &s) {
  if(!sd_) {bool ok=legacy_.saveScene(s);diagnostics.storage(false,true,ok,true,"LittleFS scene write failed",millis());return ok;}
  if(!s.id||!validScene(s))return false;
  const char *failure=nullptr;char p[80];path(p,"scenes",s.id);
  bool ok=SceneRecord::write(SD,p,&s,sizeof(s),&failure);
  if(!ok && remountCard()) {failure=nullptr;ok=SceneRecord::write(SD,p,&s,sizeof(s),&failure);}
  if(ok)knownSceneMask_|=uint64_t(1)<<(s.id-1);
  return result(ok,failure);
}
bool SdSceneStore::deleteScene(uint8_t id) {
  if(!sd_) {bool ok=legacy_.deleteScene(id);diagnostics.storage(false,true,ok,true,"LittleFS scene delete failed",millis());return ok;}
  if(id<1||id>64)return false;
  char p[80];path(p,"scenes",id);bool ok=SceneRecord::remove(SD,p);
  if(ok)knownSceneMask_&=~(uint64_t(1)<<(id-1));
  return result(ok);
}
bool SdSceneStore::loadPlaylist(ScenePlaylist &v) {
  const char* p=sd_?"/selva-scene-v2/playlists/main.bin":"/playlists/main.bin";
  bool expected=sd_?(occupied(p)||knownPlaylist_):LittleFS.exists(p);
  bool ok=sd_ ? SceneRecord::read(SD,p,&v,sizeof(v))&&validPlaylist(v) : legacy_.loadPlaylist(v);
  if(sd_&&ok)knownPlaylist_=true;
  return readObserved(sd_,p,ok,expected);
}
bool SdSceneStore::savePlaylist(const ScenePlaylist &v) {
  if(!sd_) {bool ok=legacy_.savePlaylist(v);diagnostics.storage(false,true,ok,true,"LittleFS playlist write failed",millis());return ok;}
  if(!validPlaylist(v))return false;
  const char *failure=nullptr;
  bool ok=SceneRecord::write(SD,"/selva-scene-v2/playlists/main.bin",&v,sizeof(v),&failure);
  if(!ok && remountCard()) {failure=nullptr;ok=SceneRecord::write(SD,"/selva-scene-v2/playlists/main.bin",&v,sizeof(v),&failure);}
  if(ok)knownPlaylist_=true;
  return result(ok,failure);
}
bool SdSceneStore::loadGroup(uint8_t id,FixtureGroup &v) {
  if(!sd_) {char p[48];snprintf(p,sizeof(p),"/groups/%02u.bin",id);bool expected=LittleFS.exists(p);return readObserved(false,p,legacy_.loadGroup(id,v),expected);}
  if(id<1||id>8)return false;
  char p[80];path(p,"groups",id);const uint8_t bit=1u<<(id-1);bool expected=occupied(p)||(knownGroupMask_&bit);
  bool okay=SceneRecord::read(SD,p,&v,sizeof(v))&&v.id==id&&validGroup(v);
  if(okay)knownGroupMask_|=bit;
  return readObserved(true,p,okay,expected);
}
bool SdSceneStore::saveGroup(const FixtureGroup &v) {
  if(!sd_) {bool ok=legacy_.saveGroup(v);diagnostics.storage(false,true,ok,true,"LittleFS group write failed",millis());return ok;}
  if(!v.id||!validGroup(v))return false;
  const char *failure=nullptr;char p[80];path(p,"groups",v.id);
  bool ok=SceneRecord::write(SD,p,&v,sizeof(v),&failure);
  if(!ok && remountCard()) {failure=nullptr;ok=SceneRecord::write(SD,p,&v,sizeof(v),&failure);}
  if(ok)knownGroupMask_|=1u<<(v.id-1);
  return result(ok,failure);
}
bool SdSceneStore::importLegacy() {
  if(!canImportLegacy())return false;
  Scene scene;FixtureGroup group;ScenePlaylist playlist;
  char src[80],dst[80];bool okay=true;
  // Explicit user action only. Retry copies missing records; never overwrites SD files.
  for(unsigned id=1;id<=64;++id) {
    snprintf(src,sizeof(src),"/scenes/%02u.bin",id);path(dst,"scenes",id);
    if(!LittleFS.exists(src)||occupied(dst))continue;
    if(!legacy_.loadScene(id,scene)||!saveScene(scene)) {okay=false;break;}
  }
  for(unsigned id=1;okay&&id<=8;++id) {
    snprintf(src,sizeof(src),"/groups/%02u.bin",id);path(dst,"groups",id);
    if(!LittleFS.exists(src)||occupied(dst))continue;
    if(!legacy_.loadGroup(id,group)||!saveGroup(group))okay=false;
  }
  if(okay&&LittleFS.exists("/playlists/main.bin")&&!occupied("/selva-scene-v2/playlists/main.bin"))
    okay=legacy_.loadPlaylist(playlist)&&savePlaylist(playlist);
  message_=okay ? "Copy complete; existing SD records and internal originals retained" : "Copy incomplete: source corrupt or SD I/O failed; originals retained. Retry copies missing records.";
  return okay;
}
