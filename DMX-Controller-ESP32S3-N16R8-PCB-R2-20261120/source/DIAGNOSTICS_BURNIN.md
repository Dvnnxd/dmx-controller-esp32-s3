# Diagnostics / Burn-In

Fitur monitoring untuk firmware ESP32 + W5500 + microSD existing. Buka **System → Diagnostics / Burn-In** setelah login. Diagnostics tidak menulis frame DMX, memilih sumber, menghentikan scene, memprogram alamat, mengubah pin, melakukan reconnect, mengganti storage, atau merestart controller. Hook hanya mencatat hasil operasi existing.

## Menjalankan tes

1. Siapkan beban yang ingin diuji: Art-Net dua universe, scene/playlist mandiri, atau Master/Slave. Diagnostics tidak membuat traffic atau scene otomatis.
2. Biarkan controller selesai boot dan jaringan stabil. Periksa memory baseline, backend storage, dan reset reason.
3. Pilih **2h**, **8h**, **24h**, **48h**, atau Custom **1–168 jam**, kemudian **START BURN-IN**. Untuk screening gunakan 2h; untuk pengujian lanjutan gunakan 8h, 24h, kemudian 48h.
4. Elapsed, target, persentase, minimum memory, counters, dan event log diperbarui selama tes. Halaman polling setiap 2 detik ketika terlihat; monitoring firmware tetap berjalan ketika browser ditutup.
5. Pada target duration, session berhenti otomatis dan diberi `completed=true`. Ini hanya menghentikan pencatatan session; controller tetap menjalankan beban existing.
6. **STOP** mengakhiri tes lebih awal (`completed=false`). PASS pada session ini tidak berarti target 24/48 jam selesai.
7. **EXPORT REPORT** mengunduh JSON melalui HTTP. Export tidak menulis SD. Simpan report sebelum restart atau reset counters.
8. **RESET COUNTERS** menghapus counters diagnostics, history, event log, dan hasil session. Boot count dipertahankan. Reset ditolak selama session aktif; counter controller existing tidak direset.

## PASS / WARNING / FAIL

Status session bersifat sticky: recovery tidak menghapus warning/fail yang sudah terjadi selama session. Session baru memulai penilaian baru; counters tetap kumulatif sampai reset atau reboot. Status sebelum ada session merupakan health sejak boot/reset counters. Hasil session yang sudah berhenti tetap dipertahankan, sementara metric live terus berubah.

| Rule | Default | Status |
| --- | --- | --- |
| Free heap di bawah warning | 80 KB | WARNING |
| Free heap di bawah critical | 50 KB | FAIL |
| Largest free block di bawah warning | 24 KB | WARNING |
| Free heap atau largest block turun dibanding baseline session | Lebih dari 20% | WARNING |
| Frame DMX berhasil tidak teramati pada output yang seharusnya mengirim | Lebih dari 500 ms | FAIL |
| Scene aktif tidak selesai render | Lebih dari 1.000 ms | FAIL |
| LAN yang sebelumnya tersambung tidak recover | Lebih dari 30 detik | FAIL |
| SD operasi gagal berulang | 3 operasi sejak start session / reset counters | FAIL |
| ArtDmx ditolak, heartbeat miss, disconnect atau reconnect sementara | Event teramati | WARNING |
| Operasi load/storage/transport atau persistence gagal | Error teramati, tanpa critical rule | WARNING |
| Reset saat marker burn-in masih running | Semua reset, termasuk software/power cycle | FAIL |
| Watchdog, panic, brownout di boot tanpa session aktif | Reset reason | WARNING |
| Tidak ada warning atau critical event teramati | — | PASS |

DMX stall dihitung satu kali per episode dan per output; episode baru dimulai setelah pengiriman pulih. Addressing `busy()` menonaktifkan pengamatan stall DMX sementara karena TX dapat sengaja ditahan. Setelah kembali normal ada grace sesuai timeout. Scene hold, emergency, addressing, dan local test menonaktifkan pengamatan scene stall karena renderer memang dapat tidak berjalan. Blackout normal tetap mengirim frame DMX sehingga masih dimonitor.

LAN timeout hanya dinilai setelah LAN pernah tersambung; penggunaan Wi-Fi saja atau W5500 yang tidak tersambung sejak boot tidak langsung dianggap FAIL. Tidak ada ping, ARP probe, reconnect, stress-write, atau restart tambahan.

Threshold dapat diubah di bagian **Diagnostic thresholds** ketika session berhenti. Nilainya hanya di RAM sampai reboot, dan disertakan dalam report. Batas input: memory drop 5–90%, DMX/scene timeout 500–60.000 ms, LAN timeout 5–600 detik, SD threshold 1–100, sample interval 10–3.600 detik. Heap critical harus lebih kecil dari warning. Satu KB = 1.024 bytes.

## Metric dan interpretasi

Semua timestamp firmware memakai `millis()` / uptime, bukan waktu kalender. Selisih usia frame/packet memakai pengurangan unsigned agar rollover `millis()` aman. Counter memakai `uint32_t`; storage bytes memakai `uint64_t`. Counter wrap setelah 2^32 event. Boot count dan hasil session adalah pengecualian terhadap data runtime: disimpan kecil di NVS.

### System / memory

| Field | Arti |
| --- | --- |
| `uptimeMs`, `bootCount`, `resetReason` | Uptime boot ini, jumlah boot yang berhasil tercatat di NVS, dan alasan reset ESP32 |
| `freeHeap`, `minFreeHeap`, `largestFreeBlock` | Heap tersedia, minimum ESP sejak boot, dan blok 8-bit terbesar saat pengamatan |
| `heapLowWatermark` | Minimum free heap teramati diagnostics sejak boot/reset counters; sampling housekeeping 100 ms |
| `flashUsed`, `flashTotal` | Ukuran sketch firmware dan kapasitas chip flash, bukan total seluruh file/partisi |

Memory history adalah ring 60 sample dengan interval default 60 detik. Setiap sample berisi `[timestamp, freeHeap, minFreeHeap, largestFreeBlock]`. History sekitar satu jam terakhir pada interval default; minimum session tetap mencakup seluruh 24/48 jam. Turunnya memory dapat berasal dari alokasi yang sah; penurunan konsisten saat beban stabil lebih relevan untuk dugaan leak. Largest block yang turun lebih cepat daripada free heap dapat menunjukkan fragmentasi, tetapi bukan bukti pasti.

### Network / Art-Net

| Field | Arti |
| --- | --- |
| `lanConnected`, `wifiConnected` | W5500 ready + link cached existing; Wi-Fi STA terhubung ke router. AP tidak dihitung sebagai STA connected |
| `currentIP` | Prioritas LAN connected, lalu Wi-Fi STA, lalu hotspot AP |
| `reconnectCount`, `lastNetworkError` | Transisi kembali connected setelah disconnect teramati, dan pesan disconnect terakhir |
| `artnetPacketsTotal` | ArtDmx valid yang berhasil diparse, termasuk yang kemudian ditolak oleh kebijakan receiver |
| `artnetPacketsUniverse0`, `artnetPacketsUniverse1` | Paket yang diterima receiver untuk output 1/2; label U0/U1 merujuk indeks relatif terhadap base universe yang dikonfigurasi |
| `artnetPacketsDropped` | ArtDmx valid ditolak karena mode receiver, universe, sender/transport, atau duplicate/stale sequence |
| `lastArtnetPacketMs`, `artnetLastPacketMs[2]` | Timestamp paket diterima terakhir secara global dan per output |
| `artnetActive`, `artnetReceiving[2]`, `artnetPacketsPerSecond[2]` | Receiving existing secara global/per output dan rate diterima selama interval sekitar satu detik |

ArtPoll tidak dihitung sebagai ArtDmx. Datagram malformed, oversize, atau short read tetap masuk ignored/invalid existing; tidak termasuk counter drop ArtDmx valid. Paket diterima receiver dapat ditahan oleh Scene Engine yang sedang memiliki output; counter accepted tidak berarti paket itu diterapkan ke lampu. Tidak ada estimasi paket hilang sebelum mencapai socket, dan tidak ada FAIL hanya karena Art-Net idle.

### DMX / Scene Engine

| Field | Arti |
| --- | --- |
| `dmx1FramesSent`, `dmx2FramesSent` | `wait_sent`, `write`, dan `send` berhasil pada masing-masing driver port |
| `dmx1LastFrameMs`, `dmx2LastFrameMs` | Timestamp hasil berhasil terbaru per output |
| `dmx1ErrorCount`, `dmx2ErrorCount`, `dmxStalls[2]` | Jumlah percobaan pengiriman gagal dan episode timeout per output |
| `sceneFramesRendered`, `sceneLastRenderMs` | Jumlah/timestamp pemanggilan `renderScene` yang selesai, termasuk render awal run/preview |
| `activeSceneId`, `activeSceneRuntimeMs` | Scene yang aktif sesuai SceneEngine dan runtime existing |
| `sceneStartCount`, `sceneStopCount` | Aktivasi run/preview/default/restore dan penghentian explicit/source change/emergency/hold |
| `sceneLoadErrors`, `sceneStorageErrors`, `sceneStalls` | Requested/default load gagal, kegagalan operasi storage teramati, dan episode renderer timeout |

DMX TX task hanya menambah atomic counter dan timestamp. Main loop mengambil snapshot setiap 100 ms; tidak ada akses UART/RMT dari diagnostics. Frame count mengukur hasil driver, bukan sinyal listrik atau penerimaan lampu. Scene freeze hanya dapat terdeteksi jika loop controller masih melayani diagnostics.

### Storage

| Field | Arti |
| --- | --- |
| `sdAvailable`, `littleFsFallbackActive` | Backend yang berhasil dipilih saat boot; bukan sensor card-detect fisik |
| `sdReadCount`, `sdWriteCount` | Operasi logis read / write-delete melalui SD scene store, bukan jumlah transfer SPI atau setiap retry |
| `sdErrorCount` | Operasi SD gagal setelah retry existing selesai |
| `storageReadErrors`, `storageWriteErrors` | Operasi gagal untuk backend scene, termasuk write pengaturan scene ke NVS |
| `lastSdError` | Pesan kegagalan storage terakhir; dapat berasal dari fallback/NVS, lihat module event |
| `sceneStorageUsedBytes`, `sceneFileCount` | Pemakaian filesystem backend existing dan scene valid yang terdaftar di library |

Slot kosong saat scan library tidak dianggap error. Record yang sebelumnya berhasil dibaca/ditulis kemudian hilang dianggap read error. CRC/format invalid pada record yang ada juga dihitung. Pembacaan yang berhasil pulih dari `.bak` dianggap berhasil. SD error tidak memicu pindah backend. SD tetap memakai pin/frekuensi existing (HSPI 14/27/26/25, 200 kHz), dan mekanisme retry, rename, backup, fallback, serta import tetap dijalankan oleh kode existing. Tidak ada stress-write otomatis.

### Master / Slave dan umum

| Field | Arti |
| --- | --- |
| `controllerRole` | 0 Standalone, 1 Master, 2 Slave |
| `heartbeatTxCount` | HEARTBEAT / MASTER_HELLO berhasil dikirim; Master memakai HELLO sebagai liveness heartbeat existing |
| `heartbeatRxCount` | HEARTBEAT baru diterima Master pada jalur remember existing |
| `lastMasterHeartbeatMs` | MASTER_HELLO baru yang diterima dan diterima sebagai Master oleh Slave |
| `heartbeatMissCount` | Episode node heartbeat timeout / Master lost existing; bukan estimasi setiap paket yang hilang |
| `masterLostCount`, `masterRestoreCount` | Event Master lost/restored existing |
| `nodeCountOnline`, `nodeCountOffline` | Snapshot registry node; known = online + offline |
| `masterOnline`, `failoverActive`, `lastNodeEvent` | Master seen dan tidak lost, status master lost/policy failover, dan pesan event node terakhir |
| `warningCount`, `errorCount` | Jumlah event WARNING/ERROR diagnostics; bukan penjumlahan seluruh counter transport |
| `lastWarning`, `lastError`, `lastErrorTime` | Pesan warning/error terakhir dan uptime error |

DMX error beruntun digabung menjadi satu event per periode housekeeping; detail jumlah error tetap di counter per output. Crossing critical rule dapat menambah event terpisah. Event log berisi 50 event terbaru: `timestamp`, `level`, `module`, `message`. Counter warning/error tetap kumulatif ketika event lama keluar dari ring.

## Session, reboot, dan persistence

Report `session` menyertakan `running`, `valid`, `completed`, `startTime`, `duration`, `plannedDurationHours`, `initialFreeHeap`, `currentFreeHeap`, `minimumFreeHeapDuringTest`, `initialLargestBlock`, `minimumLargestBlockDuringTest`, `resetDetected`, `durationKnown`, `errorCountAtStart`, `currentErrorCount`, dan `result`.

Namespace NVS terpisah **dmxdiag**, key **state**, menyimpan boot count, last boot reset reason, dan ringkasan/marker session. Penulisan dilakukan pada boot, START, STOP, target selesai, dan RESET COUNTERS. Tidak ada checkpoint berkala dan tidak ada penulisan event log/history ke flash. Start ditolak jika marker tidak dapat disimpan.

Jika controller reboot dengan marker `running=true`, session ditutup sebagai **FAIL**, `resetDetected=true`, `completed=false`, `durationKnown=false`. Session tidak dilanjutkan otomatis. Minimum/elapsed/counters selama boot sebelumnya tidak dapat direkonstruksi karena tidak di-checkpoint; elapsed ditampilkan **Unknown after reset**. Hasil normal STOP/completed tersimpan, tetapi log RAM dan counter runtime hilang setelah reboot. Jika penyimpanan STOP/completed gagal, ada error NVS dan marker lama dapat menyebabkan reset berikutnya terlapor sebagai interrupted.

## Membaca report dan API

Download UI memakai `burnin_report_YYYY-MM-DD.json` berdasarkan tanggal lokal browser. JSON menambahkan `exportedAt` dan `dateSource="browser clock"`; controller tidak mengasumsikan RTC/NTP. Download langsung endpoint menggunakan nama tetap `burnin_report.json`.

Bagian report: `format`, `firmware`, `result`, `metrics`, `session`, `rules`, `history`, `events`. `firmware` adalah label build diagnostics berdasarkan baseline `2.1.0-node-v1`; field firmware protokol Master/Slave existing tidak diubah. Periksa `completed` dan `durationKnown` bersama `result`; PASS sendiri tidak membuktikan 48 jam selesai. Periksa event ERROR/WARNING, baseline vs minima, umur frame, render count, dan recovery network/node. Metric live dapat terus berubah setelah STOP; field session mempertahankan akhir tes.

| Endpoint | Fungsi |
| --- | --- |
| GET `/api/diagnostics` | Snapshot lengkap |
| GET `/api/diagnostics/report` | Snapshot lengkap dengan HTTP attachment |
| POST `/api/diagnostics/start` | Form `hours=24` |
| POST `/api/diagnostics/stop` | Form kosong |
| POST `/api/diagnostics/reset` | Form kosong; session harus berhenti |
| POST `/api/diagnostics/rules` | Sembilan field rule sesuai report, memakai bytes/ms |

API memakai login, Host/Origin validation, dan token POST existing. Snapshot ditunda selama WRITE ADDRESS; controls ditolak saat addressing/reboot pending. Diagnostics dapat dibaca saat emergency; controls diagnostics tidak mengubah emergency atau output. JSON dibuat hanya saat GET ke buffer tetap 16 KB, lalu dikirim melalui writer HTTP existing yang membatasi chunk. Overflow menghasilkan HTTP 503, bukan JSON terpotong. Browser tidak mengirim ulang aksi otomatis jika hasilnya tidak pasti.

Serial:

```text
diag status
diag reset
burnin start 24
burnin stop
burnin status
```

## Performance dan batas kemampuan

- Counter jalur packet/render/I/O merupakan operasi integer/fixed-buffer; tidak ada alokasi heap diagnostics pada jalur utama.
- Housekeeping maksimal 10 Hz, history default satu sample per menit, log 50 event. Core + adapter sekitar 6 KB static RAM, ditambah response buffer tetap 16 KB. Memory baseline sudah termasuk overhead ini.
- Halaman mempertahankan theme dark navy/teal existing, tanpa chart framework. Polling berhenti saat route lain atau tab hidden. Data stale/timeout menonaktifkan aksi sampai snapshot pulih.
- Monitoring lokal tidak dapat menjelaskan freeze seluruh main loop jika diagnostics dan HTTP ikut berhenti. Snapshot browser akan stale; gunakan serial/reset reason dan pengamatan eksternal untuk kasus itu.
- W5500 link connected tidak membuktikan socket/stack bebas freeze. Paket Art-Net dan heartbeat age membantu melihat aktivitas, tetapi tidak menggantikan network capture.
- Tidak ada feedback fisik RS485/lampu atau card-detect baru. Kartu lepas diketahui melalui operasi storage berikutnya; tidak ada pembacaan tambahan untuk stress test.
- Marker reboot tidak dapat menjamin deteksi jika NVS rusak/terhapus atau power loss terjadi sebelum START selesai tersimpan.
- Pengujian host/compile tidak membuktikan perangkat stabil selama 24–48 jam. Lakukan tes hardware dengan beban nyata dan export sebelum restart.

## Build dan pengujian

```powershell
py scripts/embed_diagnostics_ui.py
py -m platformio run
py scripts/run_diagnostics_tests.py --compiler <path-ke-g++-clang++-atau-zig.exe>
```

Runner tidak mengunduh compiler dan tidak upload. UI sumber berada di `assets/diagnostics_ui.html` dan `.js`; script embed memperbarui bagian diagnostics di `web_ui.h` secara idempotent. Build memakai patch UART2 **yang sama dari proyek existing**, disalin ke `scripts/patch_esp_dmx_uart2.py` agar referensi yang semula `../../scripts/...` menjadi lokal. Default addressing flag tidak diubah. `build_src_filter` membatasi source root `.cpp`/`.ino`, sehingga host tests tidak ikut firmware.

Tes mencakup state START/STOP/completed/interrupted, simulasi 48 jam, rollover millis, memory thresholds, reset counters, DMX stall dan intentional suspension, scene stall, LAN recovery timeout, packet drop, storage thresholds, heartbeat miss/recovery, ring buffers, JSON escaping/overflow, NVS rollback dan frekuensi write, atomic TX snapshot/reset, kontrol UI, hidden-route polling, stale snapshot, custom duration, export, dan syntax JavaScript embedded.

Regresi memakai test existing yang disalin untuk Art-Net LAN/AP/STA, Scene Engine, Master/Slave, dan microSD. Fake SD dikalibrasi ke frekuensi versi SDCard **200 kHz**, serta fault rename dibuat persisten agar menguji kegagalan setelah retry existing. Test memastikan perilaku source arbitration, addressing-independent network, effects, allocation-free render, playlist/failover, protocol/retry/emergency, fallback, CRC/backup, import, removal, dan no-auto-format tetap berjalan.
