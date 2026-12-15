# DMX512 ESP32-S3 PCB R2, IP .161

[DMX_Web_MicroSD_ESP32S3.ino](DMX_Web_MicroSD_ESP32S3.ino) adalah sketch
utama untuk varian ini. Alamat LAN bawaan adalah `192.168.88.161`, dan
hotspot bawaan `NODES88161` berada di `192.168.99.161`. Konfigurasi
LAN yang sudah disimpan di NVS diutamakan saat boot.

Pemetaan GPIO diambil dari [pcb_pinout.h](../DMX-Controller-ESP32S3-N16R8-PCB-R2-20261120/source/pcb_pinout.h)
dan diperiksa saat kompilasi. W5500 memakai polling sehingga INT GPIO 9
tidak dipakai oleh driver. Pin 74HCT245 dan OLED dicatat pada peta PCB
dan tidak diaktifkan oleh firmware DMX512.

Dari root repo, siapkan folder proyek baru dengan seluruh file pendukung:

```sh
cp -R DMX-Controller-ESP32S3-N16R8-PCB-R2-20261120/source DMX_Web_MicroSD_ESP32S3
mv DMX_Web_MicroSD_ESP32S3/DMX_Web_MicroSD.ino DMX_Web_MicroSD_ESP32S3/DMX_Web_MicroSD_ESP32S3.ino
cp firmware-ip161/DMX_Web_MicroSD_ESP32S3.ino firmware-ip161/lan_config.h DMX_Web_MicroSD_ESP32S3/
pio run -d DMX_Web_MicroSD_ESP32S3 -e esp32s3_n16r8
```

Sketch bisa dibuka di Arduino IDE dari folder tersebut. Gunakan build
PlatformIO di atas untuk menerapkan konfigurasi board N16R8, partisi,
dan patch UART2 pada dependensi DMX.
