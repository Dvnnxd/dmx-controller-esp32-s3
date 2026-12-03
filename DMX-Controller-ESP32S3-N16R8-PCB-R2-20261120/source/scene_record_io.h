#pragma once
#include "scene_store.h"
#include <Arduino.h>
#include <cstdio>
#include <cstring>

// Shared binary format with LittleFS; backup transaction for FAT rename semantics.
namespace SceneRecord {
struct Header { uint32_t magic = 0x32564353, version = 1, bytes = 0, crc = 0; };
template<class FS> bool validFile(FS &fs,const char *path,size_t n) {
  auto f=fs.open(path,"r");Header h;
  if(!f||f.read(reinterpret_cast<uint8_t*>(&h),sizeof(h))!=sizeof(h)||
     h.magic!=0x32564353||!sceneRecordCompatible(h.version,h.bytes,n)||
     f.size()!=sizeof(h)+h.bytes)return false;
  n=h.bytes;
  uint8_t buf[128];uint32_t crc=~0u;
  for(size_t offset=0;offset<n;) {
    size_t count=n-offset;if(count>sizeof(buf))count=sizeof(buf);
    if(f.read(buf,count)!=count)return false;
    for(size_t i=0;i<count;++i) {crc^=buf[i];for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1)?0xedb88320u:0);}
    offset+=count;
  }
  return ~crc==h.crc;
}
template<class FS> bool readFile(FS &fs, const char *path, void *data, size_t n) {
  auto f = fs.open(path, "r");
  if (!f) return false;
  Header h;
  if (f.read(reinterpret_cast<uint8_t *>(&h), sizeof(h)) != sizeof(h) ||
      h.magic != 0x32564353 || !sceneRecordCompatible(h.version,h.bytes,n) ||
      f.size()!=sizeof(Header)+h.bytes) return false;
  if(f.read(static_cast<uint8_t *>(data), h.bytes) != h.bytes || sceneCrc(data,h.bytes) != h.crc) return false;
  if(h.bytes<n) memset(static_cast<uint8_t *>(data)+h.bytes,0,n-h.bytes);
  return true;
}
template<class FS> bool read(FS &fs, const char *path, void *data, size_t n) {
  // Avoid opening absent files: ESP32 VFS logs each expected empty library slot
  // as an error and needlessly polls an already marginal SD connection.
  if (fs.exists(path) && readFile(fs,path,data,n)) return true;
  char backup[96]; snprintf(backup,sizeof(backup),"%s.bak",path);
  return fs.exists(backup) && readFile(fs,backup,data,n);
}
template<class FS> bool write(FS &fs, const char *path, const void *data, size_t n,
                              const char **failure = nullptr) {
  auto fail = [failure](const char *message) {
    if (failure) *failure = message;
    return false;
  };
  if (failure) *failure = nullptr;
  char temp[96], backup[96];
  snprintf(temp,sizeof(temp),"%s.tmp",path); snprintf(backup,sizeof(backup),"%s.bak",path);
  if(fs.exists(backup) && validFile(fs,backup,n) && fs.exists(path) && !validFile(fs,path,n)) {
    if(!fs.remove(path))return fail("microSD: gagal menghapus file scene yang rusak");
  }
  // Do not displace the only committed copy after an interrupted prior rename.
  if (!fs.exists(path) && fs.exists(backup) && !fs.rename(backup,path))
    return fail("microSD: gagal memulihkan file backup");
  // A reset or failed verification can leave an old .tmp entry behind.  FAT
  // adapters also occasionally reject the first open while their status is
  // settling.  Clean the stale entry and retry without touching the committed
  // primary/backup files.
  if (fs.exists(temp) && !fs.remove(temp))
    return fail("microSD: gagal membersihkan file sementara lama");
  auto f = fs.open(temp,"w");
  for (unsigned attempt=1;!f && attempt<4;++attempt) {
    delay(8u * attempt);
    if (fs.exists(temp)) fs.remove(temp);
    f=fs.open(temp,"w");
  }
  if (!f) return fail("microSD: gagal membuka file sementara setelah 4 percobaan");
  Header h; h.version=n==sizeof(Scene)?2:1; h.bytes=n; h.crc=sceneCrc(data,n);
  bool ok=f.write(reinterpret_cast<const uint8_t *>(&h),sizeof(h))==sizeof(h) &&
          f.write(static_cast<const uint8_t *>(data),n)==n;
  f.flush(); f.close();
  if (!ok) { fs.remove(temp); return fail("microSD: penulisan data scene tidak lengkap"); }
  // Read back using a bounded buffer before replacing the committed file.
  // Some low-cost adapters need a short settling time after a FAT write.
  enum : uint8_t { VERIFY_OK, VERIFY_OPEN, VERIFY_SIZE, VERIFY_HEADER_READ,
                   VERIFY_HEADER_DATA, VERIFY_PAYLOAD_READ, VERIFY_PAYLOAD_DATA };
  uint8_t verify=VERIFY_OPEN;
  for(unsigned attempt=0;attempt<3 && verify!=VERIFY_OK;++attempt) {
    delay(attempt ? 12 : 4);
    auto check=fs.open(temp,"r");
    if(!check) { verify=VERIFY_OPEN; continue; }
    if(check.size()!=sizeof(h)+n) verify=VERIFY_SIZE;
    else {
      Header copy;
      if(check.read(reinterpret_cast<uint8_t *>(&copy),sizeof(copy))!=sizeof(copy))
        verify=VERIFY_HEADER_READ;
      else if(memcmp(&h,&copy,sizeof(h))) verify=VERIFY_HEADER_DATA;
      else {
        verify=VERIFY_OK;
        uint8_t buffer[128];const auto *input=static_cast<const uint8_t *>(data);
        for(size_t offset=0;verify==VERIFY_OK&&offset<n;) {
          size_t count=n-offset;if(count>sizeof(buffer))count=sizeof(buffer);
          const size_t got=check.read(buffer,count);
          if(got!=count)verify=VERIFY_PAYLOAD_READ;
          else if(memcmp(buffer,input+offset,count))verify=VERIFY_PAYLOAD_DATA;
          offset+=count;
        }
      }
    }
    check.close();
  }
  if(verify!=VERIFY_OK) {
    fs.remove(temp);
    if(verify==VERIFY_OPEN)return fail("microSD verify: file sementara tidak dapat dibuka");
    if(verify==VERIFY_SIZE)return fail("microSD verify: ukuran file berubah/tidak lengkap");
    if(verify==VERIFY_HEADER_READ)return fail("microSD verify: header tidak dapat dibaca lengkap");
    if(verify==VERIFY_HEADER_DATA)return fail("microSD verify: header berubah setelah ditulis");
    if(verify==VERIFY_PAYLOAD_READ)return fail("microSD verify: data scene terbaca tidak lengkap");
    return fail("microSD verify: isi data berubah setelah ditulis");
  }
  // Keep a previous committed copy until the new file has been published.
  if(fs.exists(backup) && !fs.remove(backup))
    return fail("microSD: gagal menghapus backup lama");
  const bool hadOld=fs.exists(path);
  if(hadOld && !fs.rename(path,backup))
    return fail("microSD: gagal membuat backup scene lama");
  if(!fs.rename(temp,path)) {
    if(hadOld) fs.rename(backup,path); // if this fails, reads recover from .bak
    return fail("microSD: gagal menerbitkan file scene baru (rename)");
  }
  return true;
}
template<class FS> bool remove(FS &fs, const char *path) {
  char backup[96], temp[96]; snprintf(backup,sizeof(backup),"%s.bak",path);snprintf(temp,sizeof(temp),"%s.tmp",path);
  const bool present=fs.exists(path)||fs.exists(backup);
  if(fs.exists(backup) && !fs.remove(backup)) return false;
  if(fs.exists(path) && !fs.remove(path)) return false;
  if(fs.exists(temp)) fs.remove(temp);
  return present;
}
}
