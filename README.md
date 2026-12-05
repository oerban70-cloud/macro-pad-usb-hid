# Macro Pad USB HID — 4 Tombol + Rotary Encoder KY-040 untuk Shortcut Edit Video

Empat tombol fisik + satu kenop putar yang menggantikan shortcut edit video
yang paling sering dipakai — tanpa menyentuh keyboard. ESP32-S3 berpura-pura
menjadi keyboard USB (USB HID), jadi komputer mengira ada keyboard sungguhan
yang mengetik. Bekerja di aplikasi edit video apa pun (CapCut, Premiere,
DaVinci Resolve, Kdenlive) tanpa driver dan tanpa software tambahan.

Video penjelasan (60 detik):
https://youtube.com/shorts/MlLtM84gN_4

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32-S3 DevKit | Otak alat + keyboard USB HID |
| 4x tombol tekan | Spasi, Ctrl+K, Ctrl+Z, Ctrl+S (aktif LOW) |
| Rotary encoder KY-040 | Putar = scrub timeline, tekan = marker |
| Kabel USB-C | Data HID + daya 5V ke komputer |

## Wiring

| Dari | Ke |
|---|---|
| Tombol 1 | ESP32-S3 GPIO4 → GND |
| Tombol 2 | ESP32-S3 GPIO5 → GND |
| Tombol 3 | ESP32-S3 GPIO6 → GND |
| Tombol 4 | ESP32-S3 GPIO7 → GND |
| KY-040 CLK | ESP32-S3 GPIO8 (interupsi) |
| KY-040 DT | ESP32-S3 GPIO9 (arah putaran) |
| KY-040 SW | ESP32-S3 GPIO10 (tombol tekan) |
| KY-040 + | ESP32-S3 3V3 |
| KY-040 GND | GND |
| ESP32-S3 USB-C | Port USB komputer |
| Semua GND | Digabung |

Skema lengkap: [schematic.png](schematic.png)

## Cara kerja

1. Tekan Tombol 1 → Spasi terkirim, video play / jeda.
2. Tekan Tombol 2 → Ctrl+K terkirim, klip terpotong di posisi playhead.
3. Tekan Tombol 3 → Ctrl+Z terkirim, langkah terakhir diurungkan.
4. Tekan Tombol 4 → Ctrl+S terkirim, proyek tersimpan.
5. Putar kenop searah jarum jam → panah kanan, timeline maju selangkah.
6. Putar kenop berlawanan arah → panah kiri, timeline mundur selangkah.
7. Tekan kenop → tombol M terkirim, marker ditambahkan di timeline.
8. Putaran dibaca lewat interupsi di kaki CLK supaya tidak ada detent yang
   terlewat: saat CLK jatuh, kondisi DT menunjukkan arah putaran.

## Konfigurasi (di awal sketch)

- `tombol[]` — tabel empat tombol: pin, modifier, tombol HID, nama fungsi.
  Tambah shortcut baru tinggal tambah satu baris di tabel ini.
- `PIN_ENC_CLK` (8) / `PIN_ENC_DT` (9) / `PIN_ENC_SW` (10) — pin KY-040.
- `DEBOUNCE_TOMBOL_MS` (50) — jeda minimum antar tekan tombol, ms.
- `DEBOUNCE_ENC_SW_MS` (250) — jeda minimum antar tekan kenop, ms.
- `TAHAN_TOMBOL_MS` (10) — lama tombol HID ditahan supaya komputer sempat
  membaca, ms.

## Catatan

- Kalau arah putaranmu terbalik di perangkat, balik satu kondisi DT di ISR
  `saatEncoderBerputar` (HIGH jadi LOW).
- Kalau aplikasimu memakai shortcut potong selain Ctrl+K (mis. B di
  Premiere, S di DaVinci), ubah saja baris Tombol 2 di tabel `tombol[]`.
- Pin yang JANGAN dipakai untuk tombol di ESP32-S3: GPIO19/20 (port USB
  native) dan GPIO0/3/45/46 (strapping pin).

## Library yang dibutuhkan

Tidak ada library tambahan — USB HID (`USBHIDKeyboard`) sudah bawaan
ESP32 core 4.0.0.

## Hasil compile (terverifikasi)

- Board: ESP32S3 Dev Module, ESP32 core 4.0.0
- Arduino CLI 1.6.0, compile 5 Des 2026
- Sketch: 392.829 byte (29% dari 1.310.720 byte)
- RAM (global): 56.496 byte (17% dari 327.680 byte)
