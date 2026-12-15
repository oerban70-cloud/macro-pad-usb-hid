/*
 * Video YouTube (Short): https://youtube.com/shorts/MlLtM84gN_4
 * Channel: Sagalana — https://www.youtube.com/@sagalana8347
 */

// Macro Pad USB HID — 4 tombol + rotary encoder KY-040 untuk shortcut edit video
//
// Cara kerja:
//   ESP32-S3 berpura-pura menjadi keyboard USB (USB HID) lewat kabel USB-C
//   yang sama untuk daya. Komputer mengira ada keyboard sungguhan, jadi
//   macro pad ini bekerja di aplikasi edit video apa pun (CapCut, Premiere,
//   DaVinci Resolve, Kdenlive) tanpa driver dan tanpa software tambahan.
//   Empat tombol mengirim shortcut yang paling sering dipakai saat edit:
//     Tombol 1 = Spasi            -> play / jeda (pause)
//     Tombol 2 = Ctrl+K           -> potong klip (split)
//     Tombol 3 = Ctrl+Z           -> urungkan (undo)
//     Tombol 4 = Ctrl+S           -> simpan proyek (save)
//   Rotary encoder KY-040:
//     Putar searah jarum jam     -> panah kanan (geser timeline maju)
//     Putar berlawanan arah      -> panah kiri  (geser timeline mundur)
//     Tekan kenop (tombol SW)    -> tombol M (tambah marker)
//   Putaran dibaca lewat interupsi di kaki CLK supaya tidak ada detent yang
//   terlewat saat loop sedang sibuk mengirim tombol. Saat CLK jatuh, kondisi
//   DT menunjukkan arah putaran: DT HIGH berarti searah jarum jam.
//   Semua tombol aktif LOW (INPUT_PULLUP, tanpa resistor luar).
//
// Wiring (ESP32-S3 DevKit):
//   Tombol 1 (Spasi)  -> GPIO4  -> GND
//   Tombol 2 (Ctrl+K) -> GPIO5  -> GND
//   Tombol 3 (Ctrl+Z) -> GPIO6  -> GND
//   Tombol 4 (Ctrl+S) -> GPIO7  -> GND
//   KY-040 CLK -> GPIO8 (interupsi), DT -> GPIO9, SW -> GPIO10,
//            + -> 3V3, GND -> GND
//   Kabel USB-C ESP32-S3 -> port USB komputer (data HID + daya 5V)
//
// Catatan pin ESP32-S3: GPIO19/20 dipakai port USB native (jangan dipakai),
//   GPIO0/3/45/46 adalah strapping pin (jangan dipakai untuk tombol).
//   Kalau arah putaranmu terbalik di perangkat, balik satu kondisi DT di
//   ISR saatEncoderBerputar (HIGH jadi LOW).
//   Kalau aplikasimu memakai shortcut potong selain Ctrl+K (mis. B di
//   Premiere, S di DaVinci), ubah saja TOMBOl_SPLIT di tabel tombol[].
//
// Library yang dipakai: USB HID bawaan ESP32 core 4.0.0 (tidak perlu
//   library tambahan). Board: ESP32S3 Dev Module (ESP32 core 4.0.0).

#include "USB.h"
#include "USBHIDKeyboard.h"

USBHIDKeyboard Keyboard;

// ---------------- konfigurasi pin ----------------
const int PIN_TOMBOL_PLAY = 4;    // Tombol 1: Spasi (play / jeda)
const int PIN_TOMBOL_SPLIT = 5;   // Tombol 2: Ctrl+K (potong klip)
const int PIN_TOMBOL_UNDO = 6;    // Tombol 3: Ctrl+Z (urungkan)
const int PIN_TOMBOL_SAVE = 7;    // Tombol 4: Ctrl+S (simpan proyek)
const int PIN_ENC_CLK = 8;        // KY-040 CLK, dibaca lewat interupsi
const int PIN_ENC_DT = 9;         // KY-040 DT, menentukan arah putaran
const int PIN_ENC_SW = 10;        // KY-040 SW, tombol tekan aktif LOW

// ---------------- konfigurasi waktu ----------------
const int DEBOUNCE_TOMBOL_MS = 50;   // jeda minimum antar tekan tombol, ms
const int DEBOUNCE_ENC_SW_MS = 250;  // jeda minimum antar tekan kenop, ms
const int TAHAN_TOMBOL_MS = 10;      // lama tombol HID ditahan, ms
const int JEDA_LOOP_MS = 5;          // jeda antar putaran loop utama, ms

// Modifier "tidak ada" untuk tombol yang mengirim satu tombol saja.
const uint8_t TANPA_MODIFIER = 0;

// ---------------- tabel tombol ----------------
// Satu baris per tombol: pin, modifier (0 = tanpa modifier), tombol HID,
// dan nama fungsinya untuk pesan Serial. Tambah shortcut baru tinggal
// tambah satu baris di sini, tanpa mengubah logika di bawah.
struct Tombol {
  int pin;
  uint8_t modifier;
  uint8_t tombol;
  const char *nama;
};

Tombol tombol[] = {
  {PIN_TOMBOL_PLAY, TANPA_MODIFIER, KEY_SPACE, "Spasi (play/jeda)"},
  {PIN_TOMBOL_SPLIT, KEY_LEFT_CTRL, 'k', "Ctrl+K (potong klip)"},
  {PIN_TOMBOL_UNDO, KEY_LEFT_CTRL, 'z', "Ctrl+Z (urungkan)"},
  {PIN_TOMBOL_SAVE, KEY_LEFT_CTRL, 's', "Ctrl+S (simpan proyek)"},
};
const int JUMLAH_TOMBOL = 4;

// Status terakhir tiap tombol (untuk deteksi tepi turun + debounce).
int statusTombolTerakhir[JUMLAH_TOMBOL] = {HIGH, HIGH, HIGH, HIGH};
unsigned long waktuTekanTerakhirMs[JUMLAH_TOMBOL] = {0, 0, 0, 0};

// Arah putaran dari interupsi: +1 searah jarum jam (panah kanan),
// -1 berlawanan arah (panah kiri), 0 belum ada putaran.
// volatile karena ditulis di ISR dan dibaca di loop utama.
volatile int arahPutaran = 0;

int statusEncSwTerakhir = HIGH;
unsigned long waktuEncSwTerakhirMs = 0;

// ---------------- kirim satu tombol / kombinasi tombol ----------------
// Menekan modifier (bila ada) lalu tombolnya, menahan sebentar supaya
// komputer sempat membaca, lalu melepas semuanya.
void kirimTombol(uint8_t modifier, uint8_t tombolHid) {
  if (modifier != TANPA_MODIFIER) {
    Keyboard.press(modifier);
  }
  Keyboard.press(tombolHid);
  delay(TAHAN_TOMBOL_MS);
  Keyboard.releaseAll();
}

// ---------------- interupsi encoder (jalan di tiap detent) ----------------
// Dipanggil saat CLK jatuh. DT HIGH = searah jarum jam (maju),
// DT LOW = berlawanan arah (mundur). Hanya mencatat arah; pengiriman
// tombol panah dilakukan di loop utama supaya ISR tetap pendek.
void IRAM_ATTR saatEncoderBerputar() {
  arahPutaran = digitalRead(PIN_ENC_DT) == HIGH ? 1 : -1;
}

// ---------------- terapkan satu detent putaran ----------------
void terapkanPutaran(int arah) {
  if (arah > 0) {
    kirimTombol(TANPA_MODIFIER, KEY_RIGHT_ARROW);
    Serial.println("Putar kanan -> panah kanan (timeline maju)");
  } else if (arah < 0) {
    kirimTombol(TANPA_MODIFIER, KEY_LEFT_ARROW);
    Serial.println("Putar kiri -> panah kiri (timeline mundur)");
  }
}

// ---------------- tangani empat tombol macro ----------------
// Deteksi tepi turun (HIGH ke LOW) dengan debounce per tombol.
void tanganiTombol() {
  unsigned long sekarangMs = millis();
  for (int i = 0; i < JUMLAH_TOMBOL; i++) {
    int status = digitalRead(tombol[i].pin);
    if (status == LOW && statusTombolTerakhir[i] == HIGH &&
        sekarangMs - waktuTekanTerakhirMs[i] >=
            (unsigned long)DEBOUNCE_TOMBOL_MS) {
      kirimTombol(tombol[i].modifier, tombol[i].tombol);
      Serial.print("Tombol ditekan: ");
      Serial.println(tombol[i].nama);
      waktuTekanTerakhirMs[i] = sekarangMs;
    }
    statusTombolTerakhir[i] = status;
  }
}

// ---------------- tangani tombol tekan encoder (marker) ----------------
// Tekan kenop KY-040 mengirim tombol M (tambah marker di timeline).
void tanganiTombolEncoder() {
  int status = digitalRead(PIN_ENC_SW);
  unsigned long sekarangMs = millis();
  if (status == LOW && statusEncSwTerakhir == HIGH &&
      sekarangMs - waktuEncSwTerakhirMs >=
          (unsigned long)DEBOUNCE_ENC_SW_MS) {
    kirimTombol(TANPA_MODIFIER, 'm');
    Serial.println("Kenop ditekan -> tombol M (tambah marker)");
    waktuEncSwTerakhirMs = sekarangMs;
  }
  statusEncSwTerakhir = status;
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < JUMLAH_TOMBOL; i++) {
    pinMode(tombol[i].pin, INPUT_PULLUP);
  }
  pinMode(PIN_ENC_CLK, INPUT_PULLUP);
  pinMode(PIN_ENC_DT, INPUT_PULLUP);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_CLK),
                  saatEncoderBerputar, FALLING);
  // Aktifkan keyboard USB HID, lalu mulai USB (TinyUSB) ESP32-S3.
  Keyboard.begin();
  USB.begin();
  Serial.println("Macro Pad USB HID siap: 4 tombol + KY-040.");
  Serial.println("Colok USB-C ke komputer, buka aplikasi edit video.");
}

void loop() {
  // Ambil dan nol-kan arah putaran secara atomik supaya tidak ada detent
  // yang hilang bila interupsi datang saat loop sedang memproses.
  int arah = 0;
  noInterrupts();
  arah = arahPutaran;
  arahPutaran = 0;
  interrupts();
  if (arah != 0) {
    terapkanPutaran(arah);
  }
  tanganiTombol();
  tanganiTombolEncoder();
  delay(JEDA_LOOP_MS);
}
