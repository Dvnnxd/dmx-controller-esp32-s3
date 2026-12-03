PAKET CONTROLLER DMX — PCB R2 / ESP32-S3 N16R8
Disiapkan: 20 November 2026

HANYA untuk ESP32-S3, flash 16 MB, PSRAM OPI 8 MB, PCB R2.
BUKAN firmware SPI, ESP32 classic, atau PCB dengan susunan pin berbeda.
Tidak mencakup update autoplay sinkron SPI/DMX yang sedang di-HOLD.

ISI
- source: source project PlatformIO, board definition, pinout dan dokumentasi.
- firmware: hasil compile terbaru, bootloader dan partition table.
- runtime + tools: Python 3.11 dan esptool 4.11 portabel untuk Windows x64.
- manifest.json: checksum firmware dan seluruh file source.
- verification: log build dan pemeriksaan paket.
Tidak disertakan konfigurasi pribadi, backup flash perangkat, isi SD, project
show, credential Wi-Fi pribadi, atau mapping milik perangkat. Pengaturan
akses bawaan pabrik di source tetap disertakan sebagaimana firmware asal.
Firmware menyimpan
kemampuan program; isi show/config perangkat adalah data terpisah.

CARA MEMINDAHKAN KE KOMPUTER LAIN
1. Salin ZIP atau seluruh folder paket. Extract ZIP dahulu; jangan menjalankan
   BAT dari tampilan isi ZIP. Windows 10/11 x64; tidak perlu install Python,
   PlatformIO atau Arduino IDE untuk upload binary.
2. Sambungkan controller DMX yang benar dengan kabel USB DATA. Jika COM belum
   muncul, periksa kabel/driver USB sesuai chip USB pada board tersebut.
3. Tutup Serial Monitor/aplikasi yang memakai COM. Lepaskan beban/lampu DMX
   selama upload. Firmware dapat menjalankan konfigurasi standalone tersimpan
   setelah reset; ini bukan jaminan semua output tetap OFF setelah upload.
4. Klik 01-CEK-PAKET.bat untuk validasi firmware tanpa menyentuh perangkat.
5. Untuk controller yang sudah menggunakan partition table paket ini, klik
   03-UPDATE-FIRMWARE.bat, pilih nomor COM lalu ketik UPDATE.
6. Untuk board baru PCB R2 N16R8, klik 04-INSTALL-BOARD-BARU.bat, pilih COM
   lalu ketik INSTALL. Ini menulis bootloader, partition table dan aplikasi.
   Jangan gunakan INSTALL untuk memaksa update board lama yang ditolak.
7. Tiap operasi upload membuat backup SELURUH flash 16 MB SEBELUM menulis,
   di folder backups. Backup wajib berhasil. Ini dapat memerlukan beberapa
   menit pada baud 115200. Backup berisi data pribadi/password: simpan aman.
8. Tunggu SUCCESS. Semua area yang ditulis diverifikasi sebelum reset.
   Periksa jaringan, patch, konfigurasi dan keluaran sebelum memasang lampu.

02-BACKUP-CONTROLLER.bat hanya membackup flash, tidak mengupload firmware.
Script tidak menjalankan erase_flash, format filesystem, atau upload filesystem.
Mode UPDATE hanya menulis aplikasi di 0x10000, tanpa mengubah NVS, partition
table dan LittleFS. Kecocokan format data/config setelah boot tetap perlu dicek.
Backup flash tidak termasuk isi microSD; salin isi kartu secara terpisah jika
dibutuhkan. Jangan membagikan folder backups ke pelanggan/komputer lain.

JIKA GAGAL CONNECT
Gunakan tombol BOOT dan RESET sesuai board: tahan BOOT, tekan/lepas RESET,
lepas BOOT, lalu pilih COM yang muncul kembali dan ulangi. Jika tidak yakin
board/pinout cocok, berhenti. Jangan memaksa --chip atau erase flash.

PIN AKTIF (GPIO, bukan nomor konektor)
DMX1 TX38 / DE39; DMX2 TX40 / DE42.
W5500 MOSI11 MISO13 SCK12 CS10 RESET14.
microSD MOSI17 MISO16 SCK18 CS15.
Lihat source/ESP32S3_PCB_R2.md dan source/pcb_pinout.h untuk detail.

COMPILE SOURCE SENDIRI (opsional)
Install VS Code + PlatformIO atau PlatformIO Core. Buka folder source yang
memuat platformio.ini. Jalankan:
  pio run -e esp32s3_n16r8
Build pertama memerlukan internet untuk dependency yang versinya dipatok.
Custom board dan script perbaikan UART2 esp_dmx sudah disertakan.
Jika firmware hasil rebuild berubah, gunakan alur PlatformIO yang ditinjau;
BAT paket ini mengharuskan binary sesuai checksum manifest paket.

HASIL PERSIAPAN
Firmware dikompilasi sukses; alat portabel, image firmware, checksum dan
rencana alamat flash diperiksa tanpa menulis perangkat. Paket belum diuji
upload ke controller fisik dari komputer kedua.
