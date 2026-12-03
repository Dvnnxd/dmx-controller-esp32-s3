# ESP32-S3 PCB R2 — Art-Net ke WS2811, 4 output

Firmware untuk ESP32-S3 N16R8. Empat jalur data WS2811 menggunakan RMT
dengan konfigurasi RGB dan 800 kbit/s. Setiap jalur menampung 170 piksel
RGB (510 slot Art-Net), dimulai dari slot 1.

| Output | GPIO | Universe Art-Net (Net 0, Sub-Net 0) |
| --- | ---: | ---: |
| 1 | 4 | 0 |
| 2 | 5 | 1 |
| 3 | 6 | 2 |
| 4 | 7 | 3 |

Nomor GPIO berbeda dari label konektor PCB R2: GPIO 4 = SIG4,
GPIO 5 = SIG3, GPIO 6 = SIG2, dan GPIO 7 = SIG1.

Hubungkan data ke DIN strip, satukan ground ESP dan power supply strip,
dan gunakan power supply sesuai tegangan strip. Gunakan level shifter
seperti 74AHCT125 yang diberi 5 V jika DIN strip memerlukan sinyal 5 V.

Kirim Art-Net UDP port 6454 ke 192.168.88.160 melalui W5500, atau
ke 192.168.99.160 saat pengirim terhubung langsung ke hotspot
NODES88160 (password SelvaLightsPro). Periksa bahwa IP LAN .160
tersedia sebelum menghubungkan board ke jaringan. Lampu mulai dalam
keadaan mati dan tiap output mati setelah 3 detik tanpa ArtDmx.

Buka dashboard di http://192.168.88.160 melalui LAN atau
http://192.168.99.160 melalui hotspot. Masuk dengan password controller
yang sama dengan hotspot. Dashboard menampilkan status koneksi, GPIO,
universe, dan penghitung ArtDmx masing-masing output. Tes warna berjalan
selama 5 detik pada output pilihan, lalu kembali ke Art-Net.

Koneksi ke router melalui Wi-Fi STA, Master/Slave, dan scene DMX
tidak tersedia dalam varian ini.
Kirim huruf i pada serial 115200 untuk membaca status jaringan dan
penghitung paket per output.

Build dengan `pio run` dari folder ini. Image gabungan
`ws2811-4ch-esp32s3.bin` untuk board baru ditulis mulai offset `0x0`.
Image gabungan mencakup rentang bootloader hingga aplikasi, termasuk
padding di lokasi NVS. Simpan backup sebelum menggunakannya pada board
yang sudah berisi konfigurasi.
