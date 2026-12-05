/*
  Sistem Peringatan Dini Kelembapan dan CO2 Lab Komputer
  Metode : Fuzzy Mamdani (2 input, 12 aturan) + prediksi tren
  Board  : ESP32 DevKit (modul ESP32-WROOM-32)
  Sensor : DHT22 dalam, DHT22 luar (koridor), sensor CO2 MH-Z19B
           (di Wokwi CO2 diganti potensiometer)
  Output : LED status, buzzer, LCD 16x2 I2C, bot Telegram
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "DHTesp.h"
#include <math.h>
#include <esp_task_wdt.h>
#include <esp_system.h>
#include <esp_idf_version.h>

// ================= PENGATURAN =================
// Untuk alat asli: salin pengaturan_alat.contoh.h menjadi pengaturan_alat.h di folder
// yang sama, lalu isi WiFi, token bot, dan PAKAI_MHZ19. File itu tidak ikut ke GitHub.
// Tanpa file itu (misalnya di Wokwi), dipakai pengaturan simulasi di bawah.
#if __has_include("pengaturan_alat.h")
#include "pengaturan_alat.h"
#else
#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASS ""
#define BOT_TOKEN "ISI_TOKEN_BOT"   // dari @BotFather
#define CHAT_ID   "ISI_CHAT_ID"     // dari @userinfobot
// 0 = simulasi (potensiometer), 1 = sensor MH-Z19B asli (UART2: RX 16, TX 17)
#define PAKAI_MHZ19 0
#endif
const char* NAMA_RUANG = "Lab Komputer";

const int PIN_DHT_DALAM = 15;
const int PIN_DHT_LUAR  = 19;
const int PIN_CO2_POT   = 34;
const int PIN_LED_HIJAU = 25;
const int PIN_LED_KUNING = 26;
const int PIN_LED_MERAH = 27;
const int PIN_BUZZER    = 13;
const int PIN_TOMBOL    = 32;   // tombol ke GND: tekan = halaman berikutnya, tahan 5 detik = restart

const unsigned long INTERVAL_BACA   = 2000;     // ms, batas minimum DHT22
const unsigned long ULANG_BAHAYA    = 600000;   // kirim ulang saat masih BAHAYA tiap 10 menit
const unsigned long JEDA_PREDIKSI   = 600000;   // pesan prediksi paling sering tiap 10 menit
const unsigned long PEMANASAN_CO2   = 180000;   // MH-Z19B butuh pemanasan 3 menit
const unsigned long UMUR_DATA_LUAR  = 60000;    // data luar terakhir masih dipakai selama 1 menit
const unsigned long BATAS_WIFI_PUTUS = 30000;   // sambung ulang WiFi jika putus lebih dari 30 detik
const unsigned long WAKTU_WATCHDOG  = 60000;    // ESP32 restart sendiri jika program macet 1 menit
const unsigned long PREDIKSI_STABIL = 60000;    // prediksi dipakai setelah muncul terus selama 1 menit
const unsigned long GANTI_HALAMAN = 3000;     // LCD berganti halaman tiap 3 detik
const unsigned long TAHAN_RESTART = 5000;     // tombol ditahan 5 detik untuk restart
const int   GAGAL_TAMPIL_LCD = 3;    // gagal baca 3 kali berturut-turut (6 detik) baru tampil di LCD
const int   GAGAL_LAPOR_BOT  = 30;   // gagal baca 30 kali berturut-turut (1 menit) dilaporkan ke bot
const int   MENIT_PREDIKSI = 30;     // prediksi dilaporkan jika BAHAYA dalam 30 menit atau kurang
const float JARAK_HISTERESIS = 3.0;  // status turun hanya jika nilai 3 poin di bawah batas
// ==============================================

DHTesp dhtDalam, dhtLuar;
LiquidCrystal_I2C* lcd = nullptr;   // alamat I2C dicari saat menyala (0x27 atau 0x3F)

// Hasil kirim: TERKIRIM, COBA_LAGI (gangguan jaringan, layak diulang), atau
// GAGAL_TETAP (misalnya token belum diisi atau salah, percuma diulang).
enum HasilKirim { TERKIRIM, COBA_LAGI, GAGAL_TETAP };

// FUZZY-BEGIN
// ---------- Fungsi keanggotaan ----------
float trap(float x, float a, float b, float c, float d) {
  if (x < a || x > d) return 0;
  if (x >= b && x <= c) return 1;
  if (x < b) return (x - a) / (b - a);
  return (d - x) / (d - c);
}
float tri(float x, float a, float b, float c) {
  if (x <= a || x >= c) return (x == b) ? 1 : 0;
  if (x == b) return 1;
  if (x < b) return (x - a) / (b - a);
  return (c - x) / (c - b);
}

// Nilai dibatasi dulu ke rentang fungsi keanggotaan, karena sensor asli bisa
// membaca di luar rentang (MH-Z19B sampai 5000 ppm). Tanpa ini semua kelompok
// bernilai 0 dan penyebab status tidak terbaca.
// Kelembapan: 0 kering, 1 normal, 2 tinggi, 3 sangat tinggi
void muKelembapan(float rh, float mu[4]) {
  if (rh < 0) rh = 0;
  if (rh > 100) rh = 100;
  mu[0] = trap(rh, 0, 0, 35, 45);
  mu[1] = trap(rh, 35, 45, 50, 60);
  mu[2] = tri(rh, 50, 65, 80);
  mu[3] = trap(rh, 70, 80, 100, 100);
}
// CO2: 0 baik, 1 sedang, 2 buruk
void muCO2(float ppm, float mu[3]) {
  if (ppm < 400) ppm = 400;
  if (ppm > 3000) ppm = 3000;
  mu[0] = trap(ppm, 400, 400, 700, 900);
  mu[1] = tri(ppm, 700, 1000, 1300);
  mu[2] = trap(ppm, 1000, 1400, 3000, 3000);
}
// Status: 0 aman, 1 waspada, 2 bahaya
float muStatus(int k, float x) {
  if (k == 0) return trap(x, 0, 0, 25, 45);
  if (k == 1) return tri(x, 30, 50, 70);
  return trap(x, 55, 75, 100, 100);
}

// Basis aturan [kelembapan][co2] -> status (12 aturan)
const int ATURAN[4][3] = {
  {1, 1, 2},   // RH kering       : baik, sedang, buruk
  {0, 0, 1},   // RH normal
  {1, 1, 2},   // RH tinggi
  {2, 2, 2}    // RH sangat tinggi
};

// Mamdani: AND = min, agregasi = max, defuzzifikasi = centroid
float hitungFuzzy(float rh, float ppm) {
  float mRH[4], mC[3];
  muKelembapan(rh, mRH);
  muCO2(ppm, mC);

  float kekuatan[3] = {0, 0, 0};
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 3; j++) {
      float w = fminf(mRH[i], mC[j]);
      int k = ATURAN[i][j];
      if (w > kekuatan[k]) kekuatan[k] = w;
    }
  }

  // Centroid dihitung tiap 0,5 dengan aturan trapesium. Hasilnya hanya selisih
  // sekitar 0,01 dari scikit-fuzzy, jadi label di dekat batas 35 dan 65 selalu sama.
  float pembilang = 0, penyebut = 0;
  for (int i = 0; i <= 200; i++) {
    float x = i * 0.5f;
    float mu = 0;
    for (int k = 0; k < 3; k++) {
      float v = fminf(muStatus(k, x), kekuatan[k]);
      if (v > mu) mu = v;
    }
    float bobot = (i == 0 || i == 200) ? 0.5f : 1.0f;
    pembilang += bobot * mu * x;
    penyebut += bobot * mu;
  }
  return (penyebut > 0) ? pembilang / penyebut : 0;
}

int labelStatus(float nilai) {
  if (nilai >= 65) return 2;
  if (nilai >= 35) return 1;
  return 0;
}

// Kelembapan absolut (gram uap air per m3)
float kelembapanAbsolut(float suhu, float rh) {
  float es = 6.112f * expf(17.67f * suhu / (suhu + 243.5f));
  return es * rh * 2.1674f / (273.15f + suhu);
}
// FUZZY-END

// ---------- Status dengan histeresis ----------
// Naik langsung. Turun hanya jika nilai sudah JARAK_HISTERESIS di bawah batas,
// supaya status tidak bolak-balik (dan bot tidak spam) saat nilai di sekitar batas.
int statusHisteresis(float nilai, int sebelumnya) {
  int st = labelStatus(nilai);
  if (sebelumnya < 0 || st >= sebelumnya) return st;
  return labelStatus(nilai + JARAK_HISTERESIS);
}

// Penyebab status diambil dari aturan fuzzy yang menghasilkan WASPADA atau BAHAYA:
// udara kering, kelembapan tinggi/sangat tinggi, dan/atau CO2 buruk. Faktor yang jauh
// lebih lemah (kurang dari separuh faktor terkuat) tidak disebut.
// masalahRH: 0 tidak ada, RH_LEMBAP terlalu lembap, RH_KERING terlalu kering.
const int RH_KERING = -1, RH_LEMBAP = 1;
void cariPenyebab(int st, float rh, float ppm, int& masalahRH, bool& masalahCO2) {
  masalahRH = 0;
  masalahCO2 = false;
  if (st == 0) return;
  float mRH[4], mC[3];
  muKelembapan(rh, mRH);
  muCO2(ppm, mC);
  float sKering = 0, sLembap = 0, sCO2 = 0;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 3; j++) {
      if (ATURAN[i][j] == 0) continue;
      float w = fminf(mRH[i], mC[j]);
      if (i == 0) sKering = fmaxf(sKering, w);
      if (i >= 2) sLembap = fmaxf(sLembap, w);
      if (j == 2) sCO2 = fmaxf(sCO2, w);
    }
  }
  float terkuat = fmaxf(fmaxf(sKering, sLembap), sCO2);
  if (sLembap > 0 && sLembap >= 0.5f * terkuat) masalahRH = RH_LEMBAP;
  else if (sKering > 0 && sKering >= 0.5f * terkuat) masalahRH = RH_KERING;
  masalahCO2 = sCO2 > 0 && sCO2 >= 0.5f * terkuat;
}

// ---------- Prediksi tren (regresi linear) ----------
const int N_RIWAYAT = 30;   // 30 sampel x 2 detik = 1 menit
float riwayatRH[N_RIWAYAT], riwayatCO2[N_RIWAYAT];
unsigned long riwayatWaktu[N_RIWAYAT];
int jumlahSampel = 0, indeksSampel = 0;

void simpanRiwayat(float rh, float ppm) {
  riwayatRH[indeksSampel] = rh;
  riwayatCO2[indeksSampel] = ppm;
  riwayatWaktu[indeksSampel] = millis();
  indeksSampel = (indeksSampel + 1) % N_RIWAYAT;
  if (jumlahSampel < N_RIWAYAT) jumlahSampel++;
}

// Kemiringan dalam satuan per menit. Memakai waktu baca sebenarnya, karena jarak
// antarsampel bisa lebih dari 2 detik saat program sedang mengirim pesan bot.
float kemiringan(float* data) {
  if (jumlahSampel < 10) return 0;
  int awal = (jumlahSampel < N_RIWAYAT) ? 0 : indeksSampel;
  float sx = 0, sy = 0, sxy = 0, sxx = 0;
  for (int i = 0; i < jumlahSampel; i++) {
    int k = (awal + i) % N_RIWAYAT;
    float x = (riwayatWaktu[k] - riwayatWaktu[awal]) / 60000.0f;
    float y = data[k];
    sx += x; sy += y; sxy += x * y; sxx += x * x;
  }
  float n = jumlahSampel;
  float pembagi = n * sxx - sx * sx;
  if (pembagi == 0) return 0;
  return (n * sxy - sx * sy) / pembagi;
}

// Menit sampai fuzzy masuk BAHAYA jika tren sekarang berlanjut, dicek tiap menit
// sampai MENIT_PREDIKSI. Mengembalikan -1 jika tidak diperkirakan BAHAYA.
// rhNanti dan ppmNanti berisi perkiraan nilai saat BAHAYA, untuk menyusun saran.
int menitKeBahaya(float rh, float ppm, float lajuRH, float lajuCO2,
                  float& rhNanti, float& ppmNanti) {
  // Kelembapan yang turun juga dihitung, karena udara kering ditambah CO2 buruk bisa BAHAYA
  if (fabsf(lajuRH) <= 0.01f && lajuCO2 <= 0.01f) return -1;   // tidak ada tren
  for (int m = 1; m <= MENIT_PREDIKSI; m++) {
    rhNanti = rh + lajuRH * m;
    ppmNanti = ppm + lajuCO2 * m;
    if (labelStatus(hitungFuzzy(rhNanti, ppmNanti)) == 2) return m;
  }
  return -1;
}

// ---------- Sensor ----------
float bacaCO2() {
#if PAKAI_MHZ19
  const uint8_t perintah[9] = {0xFF, 0x01, 0x86, 0, 0, 0, 0, 0, 0x79};
  uint8_t balas[9];
  while (Serial2.available()) Serial2.read();
  Serial2.write(perintah, 9);
  if (Serial2.readBytes(balas, 9) == 9 && balas[0] == 0xFF && balas[1] == 0x86) {
    // Checksum MH-Z19B: 0xFF dikurangi jumlah byte 1 sampai 7, ditambah 1
    uint8_t jumlah = 0;
    for (int i = 1; i < 8; i++) jumlah += balas[i];
    if ((uint8_t)(0xFF - jumlah + 1) == balas[8]) return balas[2] * 256 + balas[3];
  }
  return -1;
#else
  int adc = analogRead(PIN_CO2_POT);           // 0 sampai 4095
  return 400 + (adc / 4095.0f) * 2600;         // 400 sampai 3000 ppm
#endif
}

// ---------- Telegram ----------
String urlEncode(const String& s) {
  String hasil;
  const char* hex = "0123456789ABCDEF";
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
      hasil += c;
    } else {
      hasil += '%';
      hasil += hex[(c >> 4) & 0x0F];
      hasil += hex[c & 0x0F];
    }
  }
  return hasil;
}

// ---------- Buzzer ----------
bool buzzerNyala = false;
void matikanBuzzer() {
  if (buzzerNyala) { noTone(PIN_BUZZER); buzzerNyala = false; }
}

HasilKirim kirimTelegram(const String& pesan) {
  Serial.println("----- PESAN BOT -----");
  // Pesan bot memakai \n, terminal butuh \r\n supaya tiap baris mulai dari kiri
  String pesanSerial = pesan;
  pesanSerial.replace("\n", "\r\n");
  Serial.println(pesanSerial);
  Serial.println("---------------------");
  if (String(BOT_TOKEN) == "ISI_TOKEN_BOT") {
    Serial.println("[BOT] Token belum diisi, pesan hanya ditampilkan di Serial.");
    return GAGAL_TETAP;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[BOT] WiFi tidak terhubung, pesan dicoba lagi nanti.");
    return COBA_LAGI;
  }
  // Mengirim bisa makan waktu beberapa detik. Buzzer dimatikan dulu supaya tidak
  // berbunyi terus tanpa putus, dan watchdog direset supaya ESP32 tidak restart.
  matikanBuzzer();
  esp_task_wdt_reset();
  WiFiClientSecure klien;
  klien.setInsecure();
  klien.setHandshakeTimeout(10);   // detik. Bawaannya 120 detik, terlalu lama saat internet putus-putus
  HTTPClient http;
  http.setConnectTimeout(5000);    // ms
  http.setTimeout(5000);           // ms
  String url = String("https://api.telegram.org/bot") + BOT_TOKEN +
               "/sendMessage?chat_id=" + CHAT_ID + "&text=" + urlEncode(pesan);
  http.begin(klien, url);
  int kode = http.GET();
  http.end();
  Serial.printf("[BOT] Kode HTTP: %d\r\n", kode);
  if (kode == 200) return TERKIRIM;
  if (kode < 0 || kode == 429 || kode >= 500) return COBA_LAGI;   // jaringan, antre, atau server
  return GAGAL_TETAP;                                             // misalnya 401: token salah
}

// Pesan penting (status berubah, pengingat BAHAYA, sensor gagal, sistem menyala) yang
// gagal karena jaringan disimpan dan dicoba ulang: 30 detik, lalu jedanya dilipatgandakan
// sampai paling lama 5 menit. Hanya pesan terakhir yang disimpan, karena isinya kondisi
// terbaru ruangan.
String pesanTertunda = "";
unsigned long waktuTertunda = 0, waktuCobaLagi = 0, jedaCobaLagi = 0;

void kirimPenting(const String& pesan) {
  if (kirimTelegram(pesan) == COBA_LAGI) {
    pesanTertunda = pesan;
    waktuTertunda = waktuCobaLagi = millis();
    jedaCobaLagi = 30000;
  } else {
    pesanTertunda = "";
  }
}

void cobaKirimUlang() {
  if (pesanTertunda.length() == 0 || millis() - waktuCobaLagi < jedaCobaLagi) return;
  unsigned long menit = (millis() - waktuTertunda) / 60000;
  String catatan = "\n(Pesan ini tertunda " + String((float)menit, 0) + " menit karena gangguan jaringan)";
  if (kirimTelegram(pesanTertunda + catatan) == COBA_LAGI) {
    waktuCobaLagi = millis();
    jedaCobaLagi = (jedaCobaLagi * 2 > 300000UL) ? 300000UL : jedaCobaLagi * 2;
  } else {
    pesanTertunda = "";
  }
}

const char* NAMA_STATUS[3] = {"AMAN", "WASPADA", "BAHAYA"};

// Saran untuk bot (kalimat lengkap) dan LCD (2 baris pendek) diambil dari tabel yang
// sama, supaya isinya selalu sejalan.
struct Saran { const char* bot; const char* lcd1; const char* lcd2; };
const Saran DAFTAR_SARAN[] = {
  /* 0 */ {"Tidak perlu tindakan.", "Tidak perlu", "tindakan"},
  /* 1 */ {"Buka pintu singkat saja (2 sampai 3 menit) untuk CO2, lalu tutup. Nyalakan AC mode dry.", "Buka pintu 3 mnt", "lalu AC mode dry"},
  /* 2 */ {"Nyalakan AC mode dry.", "Nyalakan AC", "mode dry"},
  /* 3 */ {"Buka pintu singkat untuk CO2, lalu tutup. Naikkan suhu AC dan matikan mode dry.", "Buka pintu 3 mnt", "naikkan suhu AC"},
  /* 4 */ {"Naikkan suhu AC dan matikan mode dry.", "Naikkan suhu AC", "matikan mode dry"},
  /* 5 */ {"Buka pintu singkat untuk sirkulasi udara.", "Buka pintu", "untuk sirkulasi"},
  /* 6 */ {"Buka pintu untuk sirkulasi, udara luar lebih kering. AC mode dry jika ada.", "Buka pintu dan", "AC mode dry"},
  /* 7 */ {"Tahan pintu tertutup, udara luar lebih lembap. Nyalakan AC mode dry.", "Tutup pintu dan", "AC mode dry"},
  /* 8 */ {"Buka pintu sebentar, udara luar lebih kering. Atau nyalakan AC mode dry.", "Buka pintu atau", "AC mode dry"},
  /* 9 */ {"Buka pintu untuk sirkulasi, udara luar lebih lembap sehingga ikut membantu. Naikkan suhu AC dan matikan mode dry.", "Buka pintu dan", "naikkan suhu AC"},
  /* 10 */ {"Buka pintu singkat untuk CO2, lalu tutup karena udara luar tidak lebih lembap. Naikkan suhu AC dan matikan mode dry.", "Buka pintu 3 mnt", "naikkan suhu AC"},
  /* 11 */ {"Buka pintu sebentar, udara luar lebih lembap. Naikkan suhu AC dan matikan mode dry.", "Buka pintu dan", "naikkan suhu AC"},
  /* 12 */ {"Tahan pintu tertutup, udara luar tidak lebih lembap. Naikkan suhu AC dan matikan mode dry.", "Tutup pintu dan", "naikkan suhu AC"},
  /* 13 */ {"Buka pintu singkat untuk sirkulasi, jangan terlalu lama karena luar lembap.", "Buka pintu 3 mnt", "lalu tutup lagi"},
  /* 14 */ {"Buka pintu untuk sirkulasi udara.", "Buka pintu", "untuk sirkulasi"},
};

// Memilih nomor saran di DAFTAR_SARAN dari penyebab dan perbandingan udara luar
int pilihSaran(int masalahRH, bool masalahCO2, float ahDalam, float ahLuar) {
  bool lembap = masalahRH == RH_LEMBAP, kering = masalahRH == RH_KERING;
  bool luarLebihLembap = ahLuar > ahDalam + 1.0f;
  if (masalahRH == 0 && !masalahCO2) return 0;
  if (isnan(ahLuar)) {
    // Sensor luar gagal: jangan menebak udara luar lebih kering atau lebih lembap
    if (lembap && masalahCO2) return 1;
    if (lembap) return 2;
    if (kering && masalahCO2) return 3;
    if (kering) return 4;
    return 5;
  }
  if (lembap && masalahCO2) return luarLebihLembap ? 1 : 6;
  if (lembap) return luarLebihLembap ? 7 : 8;
  if (kering && masalahCO2) return luarLebihLembap ? 9 : 10;
  if (kering) return luarLebihLembap ? 11 : 12;
  return luarLebihLembap ? 13 : 14;
}

String buatSaran(int masalahRH, bool masalahCO2, float ahDalam, float ahLuar) {
  String s = DAFTAR_SARAN[pilihSaran(masalahRH, masalahCO2, ahDalam, ahLuar)].bot;
  if (isnan(ahLuar) && (masalahRH != 0 || masalahCO2))
    s += " Sensor luar tidak terbaca, saran belum membandingkan udara luar.";
  return s;
}

// masalahRH dan masalahCO2 dari cariPenyebab(). tulisPenyebab false untuk pesan
// prediksi, karena pemicunya sudah dijelaskan di baris tambahan.
String buatPesan(const char* judul, int st, float nilai, float rh, float suhu,
                 float ppm, float rhLuar, float suhuLuar, int masalahRH, bool masalahCO2,
                 bool tulisPenyebab, const String& tambahan) {
  float ahDalam = kelembapanAbsolut(suhu, rh);
  float ahLuar = kelembapanAbsolut(suhuLuar, rhLuar);
  String p = String("[") + judul + "] " + NAMA_RUANG + "\n";
  p += "Status: " + String(NAMA_STATUS[st]) + " (nilai " + String(nilai, 0) + ")\n";
  p += "Dalam: " + String(rh, 0) + "% , " + String(suhu, 1) + " C\n";
  if (isnan(rhLuar)) p += "Luar : tidak terbaca\n";
  else p += "Luar : " + String(rhLuar, 0) + "% , " + String(suhuLuar, 1) + " C\n";
  p += "CO2  : " + String(ppm, 0) + " ppm\n";
  if (tulisPenyebab) {
    if (masalahRH == RH_LEMBAP && masalahCO2) p += "Penyebab: kelembapan dan CO2 tinggi\n";
    else if (masalahRH == RH_KERING && masalahCO2) p += "Penyebab: udara terlalu kering dan CO2 tinggi\n";
    else if (masalahRH == RH_LEMBAP) p += "Penyebab: kelembapan tinggi, risiko embun dan korosi pada komputer\n";
    else if (masalahRH == RH_KERING) p += "Penyebab: udara terlalu kering, risiko listrik statis pada komputer\n";
    else if (masalahCO2) p += "Penyebab: CO2 tinggi, sirkulasi udara kurang\n";
  }
  if (tambahan.length() > 0) p += tambahan + "\n";
  p += "Saran: " + buatSaran(masalahRH, masalahCO2, ahDalam, ahLuar);
  return p;
}

// ---------- Output lokal ----------
void setLED(int st) {
  digitalWrite(PIN_LED_HIJAU, st == 0);
  digitalWrite(PIN_LED_KUNING, st == 1);
  digitalWrite(PIN_LED_MERAH, st == 2);
}

void aturBuzzer(int st) {
  // BAHAYA: bunyi putus-putus 0,5 detik
  static unsigned long terakhir = 0;
  if (st != 2) {
    matikanBuzzer();
    return;
  }
  if (millis() - terakhir >= 500) {
    terakhir = millis();
    buzzerNyala = !buzzerNyala;
    if (buzzerNyala) tone(PIN_BUZZER, 1000);
    else noTone(PIN_BUZZER);
  }
}

// Tulis dua baris LCD, sisa baris diisi spasi supaya teks lama terhapus
void tulisLCD(const char* baris1, const char* baris2) {
  lcd->setCursor(0, 0); lcd->print(baris1); for (int i = strlen(baris1); i < 16; i++) lcd->print(' ');
  lcd->setCursor(0, 1); lcd->print(baris2); for (int i = strlen(baris2); i < 16; i++) lcd->print(' ');
}

// Modul I2C LCD memakai alamat 0x20 sampai 0x27 (PCF8574) atau 0x38 sampai 0x3F
// (PCF8574A), tergantung pabrik. Dicari otomatis supaya LCD tidak kosong.
uint8_t cariAlamatLCD() {
  Wire.begin();
  const uint8_t kandidat[] = {0x27, 0x3F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
                              0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E};
  for (uint8_t a : kandidat) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("LCD ditemukan di alamat 0x%02X\r\n", a);
      return a;
    }
  }
  Serial.println("LCD tidak ditemukan, periksa kabel SDA (GPIO21), SCL (GPIO22), dan daya LCD");
  return 0x27;
}

const char* alasanMenyala() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "listrik baru dinyalakan";
    case ESP_RST_EXT:      return "tombol reset ditekan";
    case ESP_RST_SW:       return "restart lewat tombol";
    case ESP_RST_PANIC:    return "program mengalami error";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog, program sempat macet";
    case ESP_RST_BROWNOUT: return "tegangan listrik turun, periksa adaptor";
    default:               return "tidak diketahui";
  }
}

// Watchdog: ESP32 restart sendiri jika loop() macet lebih dari WAKTU_WATCHDOG
void aktifkanWatchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = WAKTU_WATCHDOG;
  cfg.idle_core_mask = 1 << 0;   // tetap mengawasi tugas idle core 0, sama seperti bawaan
  cfg.trigger_panic = true;
  esp_task_wdt_reconfigure(&cfg);
#else
  esp_task_wdt_init(WAKTU_WATCHDOG / 1000, true);
#endif
  enableLoopWDT();
}

// WiFi biasanya menyambung ulang sendiri. Jika tetap putus lebih dari
// BATAS_WIFI_PUTUS (misalnya sandi sempat ditolak saat router restart), mulai ulang.
unsigned long waktuWifiPutus = 0;
void jagaWiFi() {
  if (WiFi.status() == WL_CONNECTED) { waktuWifiPutus = 0; return; }
  if (waktuWifiPutus == 0) { waktuWifiPutus = millis(); return; }
  if (millis() - waktuWifiPutus >= BATAS_WIFI_PUTUS) {
    Serial.println("WiFi putus lebih dari 30 detik, menyambung ulang");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    waktuWifiPutus = millis();
  }
}

// ---------- Layar LCD: halaman bergantian ----------
// Tulisan memakai bahasa sehari-hari supaya mudah dipahami orang awam. Halaman:
// status, angka, saran (jika tidak AMAN), prediksi (jika ada), sensor luar (jika gagal).
const int MAKS_HALAMAN = 5;
char isiHalaman[MAKS_HALAMAN][2][17];
int jumlahHalaman = 0;        // 0 = layar sedang dipakai pesan khusus (pemanasan, sensor gagal)
int halamanSekarang = 0;
unsigned long waktuGantiHalaman = 0;
bool tombolDitahan = false;   // hitung mundur restart sedang tampil, halaman jangan ditimpa
int stDitampilkan = -1;       // status di halaman saat ini, -1 = mulai lagi dari halaman status

void tambahHalaman(const char* baris1, const char* baris2) {
  if (jumlahHalaman >= MAKS_HALAMAN) return;
  snprintf(isiHalaman[jumlahHalaman][0], 17, "%s", baris1);
  snprintf(isiHalaman[jumlahHalaman][1], 17, "%s", baris2);
  jumlahHalaman++;
}

void tulisHalaman() {
  if (jumlahHalaman == 0 || tombolDitahan) return;
  if (halamanSekarang >= jumlahHalaman) halamanSekarang = 0;
  tulisLCD(isiHalaman[halamanSekarang][0], isiHalaman[halamanSekarang][1]);
}

void susunHalaman(int st, float rh, float ppm, int masalahRH, bool masalahCO2,
                  int nomorSaran, int prediksi, bool luarGagal) {
  char b1[17], b2[17];
  jumlahHalaman = 0;

  // 1) Status dan penyebabnya ("pengap" = CO2 tinggi, udara kurang segar)
  const char* judul[3] = {"Udara: AMAN", "Udara: WASPADA", "Udara: BAHAYA!"};
  const char* sebab = "Ruangan nyaman";
  if (st > 0) {
    if (masalahRH == RH_LEMBAP && masalahCO2) sebab = "Lembap & pengap";
    else if (masalahRH == RH_KERING && masalahCO2) sebab = "Kering & pengap";
    else if (masalahRH == RH_LEMBAP) sebab = "Terlalu lembap";
    else if (masalahRH == RH_KERING) sebab = "Terlalu kering";
    else if (masalahCO2) sebab = "Udara pengap";
    else sebab = "Periksa ruangan";
  }
  tambahHalaman(judul[st], sebab);

  // 2) Angka sensor
  snprintf(b1, sizeof(b1), "Kelembapan:%4.0f%%", rh);
  snprintf(b2, sizeof(b2), "CO2: %.0f ppm", ppm);
  tambahHalaman(b1, b2);

  // 3) Saran singkat, sama dengan saran di pesan bot
  if (st > 0) tambahHalaman(DAFTAR_SARAN[nomorSaran].lcd1, DAFTAR_SARAN[nomorSaran].lcd2);

  // 4) Prediksi, paling lama 30 menit (dibatasi 2 digit supaya muat)
  if (prediksi > 0) {
    snprintf(b2, sizeof(b2), "dalam ~%d menit", prediksi > 99 ? 99 : prediksi);
    tambahHalaman("Awas! BAHAYA", b2);
  }

  // 5) Sensor luar gagal: ditulis supaya tidak gagal diam-diam
  if (luarGagal) tambahHalaman("Sensor luar", "tidak terbaca");

  // Status berubah: langsung kembali ke halaman status
  if (st != stDitampilkan) {
    stDitampilkan = st;
    halamanSekarang = 0;
    waktuGantiHalaman = millis();
  }
  tulisHalaman();
}

void aturLayar() {
  if (jumlahHalaman == 0 || millis() - waktuGantiHalaman < GANTI_HALAMAN) return;
  waktuGantiHalaman = millis();
  halamanSekarang = (halamanSekarang + 1) % jumlahHalaman;
  tulisHalaman();
}

// Layar dipakai pesan khusus (pemanasan, sensor gagal): rotasi halaman berhenti
void layarKhusus(const char* baris1, const char* baris2) {
  jumlahHalaman = 0;
  stDitampilkan = -1;
  if (!tombolDitahan) tulisLCD(baris1, baris2);
}

// ---------- Tombol ----------
// Tekan sebentar: langsung ke halaman berikutnya. Tahan: hitung mundur di LCD,
// setelah TAHAN_RESTART ESP32 restart. Dilepas sebelum itu: batal.
// Getaran kontak tombol (bounce) disaring 50 ms.
void aturTombol() {
  static bool ditekan = false, bacaanTerakhir = false;
  static unsigned long waktuBerubah = 0, waktuTekan = 0;
  bool bacaan = digitalRead(PIN_TOMBOL) == LOW;
  if (bacaan != bacaanTerakhir) { bacaanTerakhir = bacaan; waktuBerubah = millis(); }
  if (millis() - waktuBerubah < 50) return;

  if (bacaan && !ditekan) {            // baru ditekan
    ditekan = true;
    waktuTekan = millis();
  } else if (!bacaan && ditekan) {     // dilepas
    ditekan = false;
    unsigned long lama = millis() - waktuTekan;
    if (tombolDitahan) {
      tombolDitahan = false;
      Serial.println("Tombol dilepas, restart dibatalkan");
      if (jumlahHalaman > 0) tulisHalaman();
      else tulisLCD("Restart batal", "");   // ditimpa pesan khusus di pembacaan berikutnya
    } else if (lama < 1000 && jumlahHalaman > 0) {
      halamanSekarang = (halamanSekarang + 1) % jumlahHalaman;
      waktuGantiHalaman = millis();
      tulisHalaman();
    }
  } else if (ditekan) {                // masih ditahan
    unsigned long lama = millis() - waktuTekan;
    if (lama >= TAHAN_RESTART) {
      tulisLCD("Restart...", "");
      Serial.println("Tombol ditahan 5 detik, ESP32 restart");
      delay(300);
      ESP.restart();
    } else if (lama >= 1000) {
      tombolDitahan = true;
      char b1[17];
      snprintf(b1, sizeof(b1), "Restart dalam %lu", (TAHAN_RESTART - lama + 999) / 1000);
      tulisLCD(b1, "Lepas = batal");
    }
  }
}

// ---------- Program utama ----------
int statusTerakhir = -1;
unsigned long waktuKirimBahaya = 0, waktuKirimPrediksi = 0, waktuBaca = 0;
int stTerakhir = 0;
int gagalBeruntun = 0;                 // jumlah gagal baca sensor wajib berturut-turut
bool sensorGagalDilaporkan = false;
float rhLuarTerakhir = NAN, suhuLuarTerakhir = NAN;
unsigned long waktuLuarTerakhir = 0;
unsigned long waktuPrediksiMulai = 0;  // sejak kapan prediksi BAHAYA muncul terus-menerus

void setup() {
  Serial.begin(115200);
#if PAKAI_MHZ19
  Serial2.begin(9600, SERIAL_8N1, 16, 17);
  Serial2.setTimeout(200);
#endif
  pinMode(PIN_LED_HIJAU, OUTPUT);
  pinMode(PIN_LED_KUNING, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_TOMBOL, INPUT_PULLUP);

  dhtDalam.setup(PIN_DHT_DALAM, DHTesp::DHT22);
  dhtLuar.setup(PIN_DHT_LUAR, DHTesp::DHT22);

  lcd = new LiquidCrystal_I2C(cariAlamatLCD(), 16, 2);
  lcd->init();
  lcd->backlight();
  tulisLCD("Menghubungkan", "WiFi...");

  aktifkanWatchdog();

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) delay(250);
  Serial.println(WiFi.status() == WL_CONNECTED ? "WiFi terhubung" : "WiFi gagal, lanjut tanpa bot (dicoba lagi nanti)");
  lcd->clear();

  String info = String("[MENYALA] ") + NAMA_RUANG + "\nSistem mulai memantau. Penyebab menyala: " +
                alasanMenyala() + ".";
#if PAKAI_MHZ19
  info += "\nSensor CO2 pemanasan 3 menit dulu sebelum status dinilai.";
#endif
  kirimPenting(info);
}

void loop() {
  aturBuzzer(stTerakhir);
  aturTombol();
  aturLayar();

  if (millis() - waktuBaca < INTERVAL_BACA) return;
  waktuBaca = millis();

  jagaWiFi();
  cobaKirimUlang();

#if PAKAI_MHZ19
  // Selama pemanasan angka MH-Z19B belum bisa dipercaya, jadi status belum dinilai.
  // Ditandai selesai sekali saja, karena millis() kembali ke 0 setelah 49,7 hari
  // dan pemanasan tidak boleh terulang saat alat masih menyala.
  static bool pemanasanSelesai = false;
  if (!pemanasanSelesai && millis() >= PEMANASAN_CO2) pemanasanSelesai = true;
  if (!pemanasanSelesai) {
    unsigned long sisa = (PEMANASAN_CO2 - millis()) / 1000;
    char baris2[17];
    snprintf(baris2, sizeof(baris2), "sisa %lu:%02lu", sisa / 60, sisa % 60);
    layarKhusus("Pemanasan CO2", baris2);
    setLED(-1);
    Serial.printf("Sensor CO2 pemanasan, sisa %lu detik\r\n", sisa);
    return;
  }
#endif

  TempAndHumidity dalam = dhtDalam.getTempAndHumidity();
  TempAndHumidity luar = dhtLuar.getTempAndHumidity();
  float ppm = bacaCO2();
  bool gagalDalam = isnan(dalam.humidity);
  bool gagalLuar = isnan(luar.humidity);
  bool gagalCO2 = ppm < 0;

  if (gagalDalam || gagalCO2) {
    // Fuzzy butuh kelembapan dalam dan CO2, tanpa itu status tidak bisa dihitung.
    // Gagal sesekali wajar pada sensor asli, jadi baru ditampilkan setelah 3 kali
    // berturut-turut dan dilaporkan ke bot setelah 1 menit.
    gagalBeruntun++;
    Serial.printf("Gagal membaca sensor (ke-%d berturut-turut):", gagalBeruntun);
    if (gagalDalam) Serial.printf(" DHT dalam (%s)", dhtDalam.getStatusString());
    if (gagalCO2) Serial.print(" CO2");
    Serial.println();
    if (gagalBeruntun >= GAGAL_TAMPIL_LCD) {
      char baris2[17];
      snprintf(baris2, sizeof(baris2), "%s%s", gagalDalam ? "DLM " : "", gagalCO2 ? "CO2" : "");
      layarKhusus("Sensor gagal:", baris2);
      setLED(-1);           // status tidak diketahui, semua LED mati
      stTerakhir = -1;      // buzzer ikut mati
    }
    if (gagalBeruntun == GAGAL_LAPOR_BOT) {
      String nama = gagalDalam && gagalCO2 ? "DHT22 dalam dan sensor CO2" : gagalDalam ? "DHT22 dalam" : "sensor CO2";
      kirimPenting(String("[SENSOR GAGAL] ") + NAMA_RUANG + "\n" + nama +
                   " tidak terbaca selama 1 menit, status ruangan tidak bisa dinilai.\n"
                   "Saran: periksa kabel dan daya sensor.");
      sensorGagalDilaporkan = true;
    }
    return;
  }
  gagalBeruntun = 0;
  if (sensorGagalDilaporkan) {
    kirimPenting(String("[SENSOR PULIH] ") + NAMA_RUANG + "\nSensor kembali terbaca, pemantauan berjalan lagi.");
    sensorGagalDilaporkan = false;
  }

  float rh = dalam.humidity, suhu = dalam.temperature;
  float rhLuar = luar.humidity, suhuLuar = luar.temperature;
  if (!gagalLuar) {
    rhLuarTerakhir = rhLuar; suhuLuarTerakhir = suhuLuar; waktuLuarTerakhir = millis();
  } else if (!isnan(rhLuarTerakhir) && millis() - waktuLuarTerakhir < UMUR_DATA_LUAR) {
    // Sensor luar gagal sesekali: pakai data terakhir yang umurnya kurang dari 1 menit
    rhLuar = rhLuarTerakhir; suhuLuar = suhuLuarTerakhir;
    Serial.printf("Sensor luar gagal dibaca (%s), memakai data %lu detik lalu\r\n",
                  dhtLuar.getStatusString(), (millis() - waktuLuarTerakhir) / 1000);
  } else {
    // Sensor luar hanya untuk saran, jadi sistem tetap jalan tanpa perbandingan luar
    Serial.printf("Sensor luar gagal dibaca (%s), saran tanpa perbandingan luar\r\n",
                  dhtLuar.getStatusString());
  }

  float nilai = hitungFuzzy(rh, ppm);
  int st = statusHisteresis(nilai, statusTerakhir);

  simpanRiwayat(rh, ppm);
  float lajuRH = kemiringan(riwayatRH);    // % per menit
  float lajuCO2 = kemiringan(riwayatCO2);  // ppm per menit
  float rhNanti = rh, ppmNanti = ppm;
  int hasilPrediksi = (st != 2) ? menitKeBahaya(rh, ppm, lajuRH, lajuCO2, rhNanti, ppmNanti) : -1;
  // Di awal tren, data 1 menit terakhir masih bercampur data sebelum tren, jadi laju
  // terhitung terlalu kecil dan perkiraan terlalu lama. Prediksi baru dipakai setelah
  // bertahan PREDIKSI_STABIL, saat seluruh data regresi sudah berisi tren.
  if (hasilPrediksi < 0) waktuPrediksiMulai = 0;
  else if (waktuPrediksiMulai == 0) waktuPrediksiMulai = millis();
  int prediksi = (hasilPrediksi > 0 && millis() - waktuPrediksiMulai >= PREDIKSI_STABIL) ? hasilPrediksi : -1;

  setLED(st);
  Serial.printf("RH %.1f%% T %.1fC | Luar %.1f%% %.1fC | CO2 %.0f | fuzzy %.1f %s | laju RH %.2f/mnt CO2 %.1f/mnt | prediksi %d mnt\r\n",
                rh, suhu, rhLuar, suhuLuar, ppm, nilai, NAMA_STATUS[st],
                fabsf(lajuRH) < 0.005f ? 0.0f : lajuRH,    // supaya tidak tampil "-0.00"
                fabsf(lajuCO2) < 0.05f ? 0.0f : lajuCO2, hasilPrediksi);

  int masalahRH;
  bool masalahCO2;
  cariPenyebab(st, rh, ppm, masalahRH, masalahCO2);
  int nomorSaran = pilihSaran(masalahRH, masalahCO2, kelembapanAbsolut(suhu, rh),
                              kelembapanAbsolut(suhuLuar, rhLuar));
  susunHalaman(st, rh, ppm, masalahRH, masalahCO2, nomorSaran, prediksi, isnan(rhLuar));

  // 1) Status berubah
  if (st != statusTerakhir) {
    if (statusTerakhir != -1 || st != 0) {
      const char* judul = (st == 2) ? "BAHAYA" : (st == 1) ? "WASPADA" : "PULIH";
      kirimPenting(buatPesan(judul, st, nilai, rh, suhu, ppm, rhLuar, suhuLuar,
                             masalahRH, masalahCO2, true, ""));
    }
    if (st == 2) waktuKirimBahaya = millis();
    statusTerakhir = st;
  }
  // 2) Masih BAHAYA, ingatkan ulang
  else if (st == 2 && millis() - waktuKirimBahaya >= ULANG_BAHAYA) {
    kirimPenting(buatPesan("BAHAYA MASIH BERLANGSUNG", st, nilai, rh, suhu, ppm, rhLuar, suhuLuar,
                           masalahRH, masalahCO2, true, ""));
    waktuKirimBahaya = millis();
  }

  // 3) Prediksi akan masuk BAHAYA
  if (prediksi > 0 && (waktuKirimPrediksi == 0 || millis() - waktuKirimPrediksi >= JEDA_PREDIKSI)) {
    int nantiRH;
    bool nantiCO2;
    cariPenyebab(2, rhNanti, ppmNanti, nantiRH, nantiCO2);
    // Pemicu = faktor yang sedang bergerak ke arah penyebab BAHAYA
    bool trenLembap = lajuRH > 0.01f && nantiRH == RH_LEMBAP;
    bool trenKering = lajuRH < -0.01f && nantiRH == RH_KERING;
    bool trenCO2 = lajuCO2 > 0.01f && nantiCO2;
    const char* pemicu = "tren sekarang";
    if (trenLembap && trenCO2) pemicu = "kenaikan kelembapan dan CO2";
    else if (trenKering && trenCO2) pemicu = "penurunan kelembapan dan kenaikan CO2";
    else if (trenLembap) pemicu = "kenaikan kelembapan";
    else if (trenKering) pemicu = "penurunan kelembapan";
    else if (trenCO2) pemicu = "kenaikan CO2";
    String info = "Prediksi: masuk zona BAHAYA dalam sekitar " + String((float)prediksi, 0) +
                  " menit jika " + pemicu + " berlanjut";
    kirimTelegram(buatPesan("PERINGATAN DINI", st, nilai, rh, suhu, ppm, rhLuar, suhuLuar,
                            nantiRH, nantiCO2, false, info));
    waktuKirimPrediksi = millis();
  }

  stTerakhir = st;
}
