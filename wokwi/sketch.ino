/*
  Sistem Peringatan Dini Kelembapan dan Suhu Lab Komputer
  Metode : Fuzzy Mamdani (2 input: kelembapan dan suhu dalam, 12 aturan) + prediksi tren
  Board  : ESP32 DevKit (modul ESP32-WROOM-32)
  Sensor : DHT22 dalam (kelembapan dan suhu untuk fuzzy),
           DHT22 luar di koridor (hanya untuk saran)
  Output : LED status, LCD 16x2 I2C, bot Telegram, buzzer (kode bip saat ada gangguan alat)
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
// yang sama, lalu isi WiFi dan token bot. File itu tidak ikut ke GitHub.
// Tanpa file itu (misalnya di Wokwi), dipakai pengaturan simulasi di bawah.
#if __has_include("pengaturan_alat.h")
#include "pengaturan_alat.h"
#else
#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASS ""
#define BOT_TOKEN "ISI_TOKEN_BOT"   // dari @BotFather
#define CHAT_ID   "ISI_CHAT_ID"     // dari @userinfobot
#endif
// Web pemantau untuk HP (folder web/, di Vercel). Kosong = data tidak dikirim ke web.
#ifndef WEB_URL
#define WEB_URL   ""                // misalnya "https://labguard.vercel.app", tanpa / di akhir
#endif
#ifndef WEB_KUNCI
#define WEB_KUNCI ""                // sama dengan KUNCI_ALAT di pengaturan Vercel
#endif
const char* NAMA_RUANG = "Lab Komputer";

const int PIN_DHT_DALAM = 15;
const int PIN_DHT_LUAR  = 19;
const int PIN_LED_HIJAU = 25;
const int PIN_LED_KUNING = 26;
const int PIN_LED_MERAH = 27;
const int PIN_BUZZER    = 13;
const int PIN_TOMBOL    = 32;   // tombol ke GND: tekan = halaman berikutnya, tahan 5 detik = restart

const unsigned long INTERVAL_BACA   = 2000;     // ms, batas minimum DHT22
const unsigned long ULANG_BAHAYA    = 600000;   // kirim ulang saat masih BAHAYA tiap 10 menit
const unsigned long TUNDA_PESAN     = 120000;   // pesan WASPADA dan PULIH dikirim jika status bertahan 2 menit
const unsigned long JEDA_PREDIKSI   = 600000;   // pesan prediksi paling sering tiap 10 menit
const unsigned long UMUR_DATA_LUAR  = 60000;    // data luar terakhir masih dipakai selama 1 menit
const unsigned long BATAS_WIFI_PUTUS = 30000;   // sambung ulang WiFi jika putus lebih dari 30 detik
const unsigned long WAKTU_WATCHDOG  = 60000;    // ESP32 restart sendiri jika program macet 1 menit
const unsigned long PREDIKSI_STABIL = 60000;    // prediksi dipakai setelah muncul terus selama 1 menit
const unsigned long GANTI_HALAMAN = 10000;    // LCD berganti halaman tiap 10 detik
const unsigned long TAHAN_RESTART = 5000;     // tombol ditahan 5 detik untuk restart
const unsigned long ULANG_KODE_BIP = 5000;    // kode bip diulang tiap 5 detik selama gangguan belum selesai
const unsigned long WIFI_PUTUS_BIP = 10000;   // WiFi putus sebentar diabaikan, baru berbunyi setelah 10 detik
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

// Keadaan terbaru ruangan, disalin oleh loop() tiap selesai membaca sensor dan dibaca
// oleh tugas perintah bot (/suhu, /status, ...) yang berjalan terpisah di core 0.
// Disalin di dalam kunci supaya tugas perintah tidak membaca data setengah diperbarui.
struct Keadaan {
  bool ada = false;          // sudah pernah terbaca sejak menyala
  bool dalamGagal = false;   // DHT22 dalam gagal 3 kali berturut-turut atau lebih
  float rh = NAN, suhu = NAN, rhLuar = NAN, suhuLuar = NAN, nilai = 0;
  int st = 0, masalahRH = 0, masalahSuhu = 0;
  int prediksi = -1;         // menit ke BAHAYA yang sudah stabil, -1 = tidak ada
  bool prediksiDipastikan = false;   // ada tanda BAHAYA tetapi belum bertahan 1 menit
  bool trenSiap = false;     // data tren sudah cukup (minimal 10 sampel)
  float lajuRH = 0, lajuSuhu = 0;
  bool adaTertunda = false;  // ada pesan penting yang sedang dicoba ulang
};
Keadaan keadaan;
portMUX_TYPE kunciKeadaan = portMUX_INITIALIZER_UNLOCKED;

// ---------- Jejak restart ----------
// Bagian program yang sedang jalan dicatat di memori RTC. Memori ini tidak terhapus saat
// ESP32 restart karena watchdog atau error (hanya saat listrik baru menyala), jadi setelah
// restart pesan MENYALA bisa menyebut bagian yang macet tanpa membuka Serial.
enum BagianJejak : uint8_t { JEJAK_LOOP, JEJAK_PERINTAH, JEJAK_WEB, JUMLAH_BAGIAN };
enum TahapJejak : uint8_t {
  TAHAP_KOSONG, TAHAP_MENYALA, TAHAP_LAYAR, TAHAP_WIFI, TAHAP_SENSOR, TAHAP_HITUNG,
  TAHAP_MENUNGGU, TAHAP_OLAH, TAHAP_SAMBUNG, TAHAP_JAWABAN, TAHAP_TUTUP, JUMLAH_TAHAP
};
const char* NAMA_TAHAP[JUMLAH_TAHAP] = {
  "belum jalan", "menyala (setup)", "layar dan tombol", "jaga WiFi", "baca sensor",
  "hitung dan susun layar", "menunggu jadwal", "olah data", "sambung dan kirim ke server",
  "baca jawaban server", "tutup koneksi"
};
const char* NAMA_BAGIAN[JUMLAH_BAGIAN] = {"Program utama", "Perintah bot", "Kirim web"};
// Penanda isi memori RTC sah (bukan sisa acak). Ganti angkanya jika isi JejakRTC diubah.
const uint32_t TANDA_JEJAK = 0x4C47344A;
struct JejakRTC {
  uint32_t tanda;
  uint32_t jumlahRestart;               // restart sejak listrik menyala (watchdog, error, tombol)
  uint32_t restartWatchdog;
  uint8_t tahap[JUMLAH_BAGIAN];
  uint32_t waktuTahap[JUMLAH_BAGIAN];   // millis() saat tahap terakhir dicatat
  uint32_t waktuWatchdog;               // millis() saat watchdog tugas terpicu, 0 = tidak
  char macet[64];                       // tugas yang tidak mereset watchdog
};
RTC_NOINIT_ATTR JejakRTC jejakRTC;
JejakRTC jejakLalu;          // salinan jejak sebelum restart, untuk pesan MENYALA
bool jejakLaluAda = false;

// Hitungan sejak menyala, dikirim ke web dan /alat supaya gangguan jaringan terlihat dari jauh
volatile uint32_t gagalWeb = 0, gagalBot = 0, kirimWebTerlama = 0;   // terlama dalam ms
volatile int kodeGagalWeb = 0, kodeGagalBot = 0;

void catatTahap(uint8_t bagian, uint8_t tahap) {
  jejakRTC.tahap[bagian] = tahap;
  jejakRTC.waktuTahap[bagian] = millis();
}

// Dipanggil watchdog tugas sesaat sebelum restart, di dalam interupsi. Nama tugas yang
// tidak mereset watchdog (misalnya loopTask) disalin ke memori RTC. Hanya menyalin huruf,
// tanpa Serial atau String, karena berjalan di dalam interupsi.
static int panjangMacet = 0;
static void IRAM_ATTR simpanTeksMacet(void*, const char* teks) {
  while (*teks && panjangMacet < (int)sizeof(jejakRTC.macet) - 1) jejakRTC.macet[panjangMacet++] = *teks++;
  jejakRTC.macet[panjangMacet] = 0;
}
extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void) {
  jejakRTC.waktuWatchdog = millis();
  panjangMacet = 0;
  jejakRTC.macet[0] = 0;
  esp_task_wdt_print_triggered_tasks(simpanTeksMacet, nullptr, nullptr);
}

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
// membaca di luar rentang (DHT22 sampai -40 dan 80 C). Tanpa ini semua kelompok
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
// Suhu (C): 0 dingin, 1 nyaman, 2 panas
void muSuhu(float suhu, float mu[3]) {
  if (suhu < 10) suhu = 10;
  if (suhu > 40) suhu = 40;
  mu[0] = trap(suhu, 10, 10, 20, 23);
  mu[1] = trap(suhu, 20, 23, 26, 29);
  mu[2] = trap(suhu, 26, 29, 40, 40);
}
// Status: 0 aman, 1 waspada, 2 bahaya
float muStatus(int k, float x) {
  if (k == 0) return trap(x, 0, 0, 25, 45);
  if (k == 1) return tri(x, 30, 50, 70);
  return trap(x, 55, 75, 100, 100);
}

// Basis aturan [kelembapan][suhu] -> status (12 aturan)
const int ATURAN[4][3] = {
  {1, 1, 2},   // RH kering       : dingin, nyaman, panas
  {1, 0, 1},   // RH normal
  {1, 1, 2},   // RH tinggi
  {2, 2, 2}    // RH sangat tinggi
};

// Mamdani: AND = min, agregasi = max, defuzzifikasi = centroid
float hitungFuzzy(float rh, float suhu) {
  float mRH[4], mT[3];
  muKelembapan(rh, mRH);
  muSuhu(suhu, mT);

  float kekuatan[3] = {0, 0, 0};
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 3; j++) {
      float w = fminf(mRH[i], mT[j]);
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
// udara kering atau lembap, dan/atau suhu dingin atau panas. Faktor yang jauh lebih
// lemah (kurang dari separuh faktor terkuat) tidak disebut.
// masalahRH: 0 tidak ada, RH_LEMBAP terlalu lembap, RH_KERING terlalu kering.
// masalahSuhu: 0 tidak ada, SUHU_PANAS terlalu panas, SUHU_DINGIN terlalu dingin.
const int RH_KERING = -1, RH_LEMBAP = 1;
const int SUHU_DINGIN = -1, SUHU_PANAS = 1;
void cariPenyebab(int st, float rh, float suhu, int& masalahRH, int& masalahSuhu) {
  masalahRH = 0;
  masalahSuhu = 0;
  if (st == 0) return;
  float mRH[4], mT[3];
  muKelembapan(rh, mRH);
  muSuhu(suhu, mT);
  float sKering = 0, sLembap = 0, sDingin = 0, sPanas = 0;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 3; j++) {
      if (ATURAN[i][j] == 0) continue;
      float w = fminf(mRH[i], mT[j]);
      if (i == 0) sKering = fmaxf(sKering, w);
      if (i >= 2) sLembap = fmaxf(sLembap, w);
      if (j == 0) sDingin = fmaxf(sDingin, w);
      if (j == 2) sPanas = fmaxf(sPanas, w);
    }
  }
  float terkuat = fmaxf(fmaxf(sKering, sLembap), fmaxf(sDingin, sPanas));
  if (sLembap > 0 && sLembap >= 0.5f * terkuat) masalahRH = RH_LEMBAP;
  else if (sKering > 0 && sKering >= 0.5f * terkuat) masalahRH = RH_KERING;
  if (sPanas > 0 && sPanas >= 0.5f * terkuat) masalahSuhu = SUHU_PANAS;
  else if (sDingin > 0 && sDingin >= 0.5f * terkuat) masalahSuhu = SUHU_DINGIN;
}

// ---------- Prediksi tren (regresi linear) ----------
const int N_RIWAYAT = 30;   // 30 sampel x 2 detik = 1 menit
float riwayatRH[N_RIWAYAT], riwayatSuhu[N_RIWAYAT];
unsigned long riwayatWaktu[N_RIWAYAT];
int jumlahSampel = 0, indeksSampel = 0;

void simpanRiwayat(float rh, float suhu) {
  riwayatRH[indeksSampel] = rh;
  riwayatSuhu[indeksSampel] = suhu;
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
// rhNanti dan suhuNanti berisi perkiraan nilai saat BAHAYA, untuk menyusun saran.
int menitKeBahaya(float rh, float suhu, float lajuRH, float lajuSuhu,
                  float& rhNanti, float& suhuNanti) {
  // Naik dan turun sama-sama dihitung, karena udara kering ditambah suhu panas juga BAHAYA
  if (fabsf(lajuRH) <= 0.01f && fabsf(lajuSuhu) <= 0.01f) return -1;   // tidak ada tren
  for (int m = 1; m <= MENIT_PREDIKSI; m++) {
    rhNanti = rh + lajuRH * m;
    suhuNanti = suhu + lajuSuhu * m;
    if (labelStatus(hitungFuzzy(rhNanti, suhuNanti)) == 2) return m;
  }
  return -1;
}

// ---------- Telegram ----------
// Angka bulat tanpa spasi. String(x, 0) menambah spasi di depan angka satu digit
// (terbukti: "tertunda  0 menit"), jadi pakai ini untuk angka tanpa desimal.
String bulat(float x) { return String((long)lroundf(x)); }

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

bool tokenKosong() { return String(BOT_TOKEN) == "ISI_TOKEN_BOT"; }

// Satu permintaan ke API Telegram, misalnya "sendMessage?..." atau "getUpdates?...".
// batasMs = lama menunggu jawaban. Isi jawaban hanya diambil jika kode 200.
// bagian = siapa yang memanggil (JEJAK_LOOP atau JEJAK_PERINTAH), untuk jejak restart.
int mintaTelegram(const String& metode, String* jawaban, uint16_t batasMs, uint8_t bagian) {
  uint8_t tahapSebelum = jejakRTC.tahap[bagian];
  catatTahap(bagian, TAHAP_SAMBUNG);
  WiFiClientSecure klien;
  // Sertifikat server diperiksa dengan daftar CA bawaan (Mozilla), supaya alat menolak
  // server palsu dan token atau kunci tidak terkirim ke penyadap di WiFi.
  klien.useBuiltinCACertBundle();
  klien.setHandshakeTimeout(10);   // detik. Bawaannya 120 detik, terlalu lama saat internet putus-putus
  HTTPClient http;
  http.setConnectTimeout(5000);    // ms
  http.setTimeout(batasMs);
  http.begin(klien, String("https://api.telegram.org/bot") + BOT_TOKEN + "/" + metode);
  int kode = http.GET();
  if (kode == 200 && jawaban) {
    catatTahap(bagian, TAHAP_JAWABAN);
    *jawaban = http.getString();
  }
  catatTahap(bagian, TAHAP_TUTUP);
  http.end();
  if (kode != 200) {
    __atomic_add_fetch(&gagalBot, 1, __ATOMIC_RELAXED);   // dipanggil dari dua core
    kodeGagalBot = kode;
  }
  catatTahap(bagian, tahapSebelum);
  return kode;
}

void tampilkanPesan(const String& pesan) {
  Serial.println("----- PESAN BOT -----");
  // Pesan bot memakai \n, terminal butuh \r\n supaya tiap baris mulai dari kiri
  String pesanSerial = pesan;
  pesanSerial.replace("\n", "\r\n");
  Serial.println(pesanSerial);
  Serial.println("---------------------");
}

HasilKirim hasilDariKode(int kode) {
  Serial.printf("[BOT] Kode HTTP: %d\r\n", kode);
  if (kode == 200) return TERKIRIM;
  if (kode < 0 || kode == 429 || kode >= 500) return COBA_LAGI;   // jaringan, antre, atau server
  return GAGAL_TETAP;                                             // misalnya 401: token salah
}

String metodeKirim(const String& pesan) {
  return String("sendMessage?chat_id=") + CHAT_ID + "&text=" + urlEncode(pesan);
}

// Dipanggil dari loop()
HasilKirim kirimTelegram(const String& pesan) {
  tampilkanPesan(pesan);
  if (tokenKosong()) {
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
  return hasilDariKode(mintaTelegram(metodeKirim(pesan), nullptr, 5000, JEJAK_LOOP));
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
  String catatan = "\n\n(Pesan ini tertunda " + String(menit) + " menit karena gangguan jaringan)";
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
  /* 1 */ {"Nyalakan AC mode dry.", "Nyalakan AC", "mode dry"},
  /* 2 */ {"Naikkan suhu AC dan matikan mode dry.", "Naikkan suhu AC", "matikan mode dry"},
  /* 3 */ {"Buka pintu sebentar, udara luar lebih kering. Atau nyalakan AC mode dry.", "Buka pintu atau", "AC mode dry"},
  /* 4 */ {"Tahan pintu tertutup, udara luar tidak lebih kering. Nyalakan AC mode dry.", "Tutup pintu dan", "AC mode dry"},
  /* 5 */ {"Buka pintu sebentar, udara luar lebih lembap. Naikkan suhu AC dan matikan mode dry.", "Buka pintu dan", "naikkan suhu AC"},
  /* 6 */ {"Tahan pintu tertutup, udara luar tidak lebih lembap. Naikkan suhu AC dan matikan mode dry.", "Tutup pintu dan", "naikkan suhu AC"},
  /* 7 */ {"Pastikan AC menyala, turunkan suhu AC, dan tutup pintu supaya udara dingin tidak keluar.", "Turunkan suhu AC", "dan tutup pintu"},
  /* 8 */ {"Naikkan suhu AC ke 23 sampai 26 C, ruangan terlalu dingin.", "Naikkan suhu AC", "ke 23-26 C"},
  /* 9 */ {"Tutup pintu, pastikan AC menyala, dan turunkan suhu AC. AC yang mendinginkan juga mengurangi kelembapan.", "Turunkan suhu AC", "dan tutup pintu"},
  /* 10 */ {"Naikkan suhu AC dan nyalakan mode dry, supaya ruangan tidak dingin dan lembap.", "Naikkan suhu AC", "pakai mode dry"},
  /* 11 */ {"Pastikan AC menyala dengan mode cool (bukan dry), lalu tutup pintu.", "AC mode cool", "dan tutup pintu"},
};

// Memilih nomor saran di DAFTAR_SARAN dari penyebab. Udara luar (kelembapan absolut)
// hanya dipakai saat masalahnya kelembapan saja; masalah suhu diatasi lewat AC dengan
// pintu tertutup, jadi tidak bergantung pada udara luar.
bool saranPakaiLuar(int masalahRH, int masalahSuhu) {
  return masalahRH != 0 && masalahSuhu == 0;
}

int pilihSaran(int masalahRH, int masalahSuhu, float ahDalam, float ahLuar) {
  bool lembap = masalahRH == RH_LEMBAP, kering = masalahRH == RH_KERING;
  bool panas = masalahSuhu == SUHU_PANAS, dingin = masalahSuhu == SUHU_DINGIN;
  if (masalahRH == 0 && masalahSuhu == 0) return 0;
  if (lembap && panas) return 9;
  if (lembap && dingin) return 10;
  if (kering && panas) return 11;
  if (kering && dingin) return 2;
  if (panas) return 7;
  if (dingin) return 8;
  // Kelembapan saja: bandingkan dengan udara luar. Sensor luar gagal: jangan menebak.
  // Selisih di bawah 1 g/m3 dianggap sama saja, membuka pintu tidak membantu.
  bool luarLebihKering = ahLuar < ahDalam - 1.0f;
  bool luarLebihLembap = ahLuar > ahDalam + 1.0f;
  if (lembap) return isnan(ahLuar) ? 1 : luarLebihKering ? 3 : 4;
  return isnan(ahLuar) ? 2 : luarLebihLembap ? 5 : 6;
}

String buatSaran(int masalahRH, int masalahSuhu, float ahDalam, float ahLuar) {
  String s = DAFTAR_SARAN[pilihSaran(masalahRH, masalahSuhu, ahDalam, ahLuar)].bot;
  if (isnan(ahLuar) && saranPakaiLuar(masalahRH, masalahSuhu))
    s += " Sensor luar tidak terbaca, saran belum membandingkan udara luar.";
  return s;
}

// Nilai fuzzy (0 sampai 100) tidak ditulis di pesan bot atas permintaan Zacky,
// karena membingungkan orang awam. Nilainya tetap tampil di Serial Monitor.
String barisStatus(int st, float nilai) {
  return "Status: " + String(NAMA_STATUS[st]);
}

String teksPenyebab(int masalahRH, int masalahSuhu) {
  bool lembap = masalahRH == RH_LEMBAP, kering = masalahRH == RH_KERING;
  bool panas = masalahSuhu == SUHU_PANAS, dingin = masalahSuhu == SUHU_DINGIN;
  if (lembap && panas) return "ruangan panas dan lembap, terasa gerah dan komputer mudah kepanasan";
  if (lembap && dingin) return "ruangan dingin dan lembap, risiko embun pada perangkat";
  if (kering && panas) return "ruangan panas dan kering, AC kemungkinan tidak mendinginkan";
  if (kering && dingin) return "ruangan dingin dan kering, risiko listrik statis pada komputer";
  if (lembap) return "kelembapan tinggi, risiko embun dan korosi pada komputer";
  if (kering) return "udara terlalu kering, risiko listrik statis pada komputer";
  if (panas) return "suhu terlalu panas, tidak nyaman dan komputer mudah kepanasan";
  if (dingin) return "suhu terlalu dingin, tidak nyaman dan boros listrik AC";
  return "";
}

// masalahRH dan masalahSuhu dari cariPenyebab(). tulisPenyebab false untuk pesan
// prediksi, karena pemicunya sudah dijelaskan di baris tambahan.
// Bagian pesan dipisah baris kosong supaya mudah dibaca di HP.
String buatPesan(const char* judul, int st, float nilai, float rh, float suhu,
                 float rhLuar, float suhuLuar, int masalahRH, int masalahSuhu,
                 bool tulisPenyebab, const String& tambahan) {
  float ahDalam = kelembapanAbsolut(suhu, rh);
  float ahLuar = kelembapanAbsolut(suhuLuar, rhLuar);
  String p = String("[") + judul + "] " + NAMA_RUANG + "\n";
  p += barisStatus(st, nilai) + "\n\n";
  p += "Dalam: " + bulat(rh) + "%, " + String(suhu, 1) + " C\n";
  if (isnan(rhLuar)) p += "Luar: tidak terbaca\n\n";
  else p += "Luar: " + bulat(rhLuar) + "%, " + String(suhuLuar, 1) + " C\n\n";
  String sebab = teksPenyebab(masalahRH, masalahSuhu);
  if (tulisPenyebab && sebab.length() > 0) p += "Penyebab: " + sebab + "\n\n";
  if (tambahan.length() > 0) p += tambahan + "\n\n";
  p += "Saran: " + buatSaran(masalahRH, masalahSuhu, ahDalam, ahLuar);
  return p;
}

// ---------- Perintah bot (/suhu, /status, ...) ----------
// Berjalan di tugas terpisah (core 0) supaya loop() tidak tertahan saat menunggu pesan.
// Tugas ini memakai "long polling": bertanya ke Telegram apakah ada pesan baru dan
// menunggu sampai 25 detik. Pesan yang datang langsung dijawab, jadi balasan cepat.
// Hanya chat dengan CHAT_ID yang dijawab, chat dari orang lain diabaikan.
const char* DAFTAR_PERINTAH =
  "/status: kondisi lengkap, penyebab, dan saran\n"
  "/suhu: suhu dalam dan luar\n"
  "/kelembapan: kelembapan dalam dan luar\n"
  "/saran: apa yang perlu dilakukan\n"
  "/prediksi: perkiraan menuju BAHAYA\n"
  "/alat: kondisi alat (WiFi, sensor, lama menyala)\n"
  "/bantuan: daftar perintah ini";

// Daftar untuk tombol menu "/" di Telegram (setMyCommands)
const char* MENU_PERINTAH =
  "[{\"command\":\"status\",\"description\":\"Kondisi lengkap, penyebab, dan saran\"},"
  "{\"command\":\"suhu\",\"description\":\"Suhu dalam dan luar\"},"
  "{\"command\":\"kelembapan\",\"description\":\"Kelembapan dalam dan luar\"},"
  "{\"command\":\"saran\",\"description\":\"Apa yang perlu dilakukan\"},"
  "{\"command\":\"prediksi\",\"description\":\"Perkiraan menuju BAHAYA\"},"
  "{\"command\":\"alat\",\"description\":\"Kondisi alat: WiFi, sensor, lama menyala\"},"
  "{\"command\":\"bantuan\",\"description\":\"Daftar perintah\"}]";

Keadaan salinKeadaan() {
  portENTER_CRITICAL(&kunciKeadaan);
  Keadaan k = keadaan;
  portEXIT_CRITICAL(&kunciKeadaan);
  return k;
}

String angkaLuar(float nilai, int digit, const char* satuan) {
  if (isnan(nilai)) return "tidak terbaca";
  return (digit == 0 ? bulat(nilai) : String(nilai, digit)) + satuan;
}

String arahTren(float laju, const char* satuan) {
  if (fabsf(laju) < 0.05f) return "stabil";
  return String(laju > 0 ? "naik " : "turun ") + String(fabsf(laju), 1) + satuan + " per menit";
}

// Lama waktu dalam bahasa sehari-hari, misalnya "3 jam 12 menit"
String teksLama(unsigned long ms) {
  unsigned long menit = ms / 60000;
  if (menit < 60) return String(menit) + " menit";
  unsigned long jam = menit / 60;
  if (jam < 24) return String(jam) + " jam " + String(menit % 60) + " menit";
  return String(jam / 24) + " hari " + String(jam % 24) + " jam";
}
String lamaMenyala() { return teksLama(millis()); }

String jawabPerintah(String perintah) {
  perintah.trim();
  perintah.toLowerCase();
  int potong = perintah.indexOf('@');          // "/suhu@NamaBot" di grup
  if (potong > 0) perintah = perintah.substring(0, potong);
  potong = perintah.indexOf(' ');
  if (potong > 0) perintah = perintah.substring(0, potong);
  if (perintah.startsWith("/")) perintah = perintah.substring(1);

  if (perintah == "start" || perintah == "bantuan" || perintah == "help")
    return String("[BANTUAN] ") + NAMA_RUANG + "\n\nPerintah yang bisa dipakai:\n\n" + DAFTAR_PERINTAH;

  Keadaan k = salinKeadaan();
  String kepala = String("] ") + NAMA_RUANG + "\n\n";

  if (perintah == "alat") {
    String p = "[ALAT" + kepala;
    p += "Menyala sejak: " + lamaMenyala() + " lalu\n";
    if (WiFi.status() == WL_CONNECTED) {
      int rssi = WiFi.RSSI();
      const char* mutu = rssi >= -60 ? "kuat" : rssi >= -75 ? "sedang" : "lemah";
      p += "WiFi: tersambung, sinyal " + String(mutu) + " (" + String(rssi) + " dBm)\n";
    } else {
      p += "WiFi: putus\n";
    }
    p += String("Sensor dalam: ") + (!k.ada ? "belum terbaca" : k.dalamGagal ? "GAGAL dibaca" : "terbaca") + "\n";
    p += String("Sensor luar: ") + (isnan(k.rhLuar) ? "tidak terbaca" : "terbaca") + "\n";
    p += String("Pesan tertunda: ") + (k.adaTertunda ? "ada, sedang dicoba ulang" : "tidak ada") + "\n";
    p += "Restart sejak listrik menyala: " + String(jejakRTC.jumlahRestart) + " kali (watchdog " +
         String(jejakRTC.restartWatchdog) + ")\n";
    p += "Gagal kirim sejak menyala: web " + String(gagalWeb) + ", bot " + String(gagalBot) + "\n";
    p += "Kirim web paling lama: " + String(kirimWebTerlama / 1000.0f, 1) + " detik";
    return p;
  }

  // Perintah lain butuh data sensor dalam
  String judul = perintah == "suhu" ? "SUHU" : perintah == "kelembapan" ? "KELEMBAPAN"
               : perintah == "status" ? "STATUS" : perintah == "saran" ? "SARAN"
               : perintah == "prediksi" ? "PREDIKSI" : "";
  if (judul.length() == 0)
    return "Perintah tidak dikenal. Ketik /bantuan untuk melihat daftar perintah.";
  if (!k.ada) return "[" + judul + kepala + "Data belum ada, alat baru menyala. Coba lagi beberapa detik lagi.";
  if (k.dalamGagal)
    return "[" + judul + kepala + "DHT22 dalam tidak terbaca, status ruangan tidak bisa dinilai.\n\n"
           "Saran: periksa kabel dan daya sensor.";

  if (perintah == "status")
    return buatPesan("STATUS", k.st, k.nilai, k.rh, k.suhu, k.rhLuar, k.suhuLuar,
                     k.masalahRH, k.masalahSuhu, true, "");
  if (perintah == "suhu")
    return "[SUHU" + kepala + "Dalam: " + String(k.suhu, 1) + " C\n" +
           "Luar: " + angkaLuar(k.suhuLuar, 1, " C") + "\n\n" + barisStatus(k.st, k.nilai);
  if (perintah == "kelembapan")
    return "[KELEMBAPAN" + kepala + "Dalam: " + bulat(k.rh) + "%\n" +
           "Luar: " + angkaLuar(k.rhLuar, 0, "%") + "\n\n" + barisStatus(k.st, k.nilai);
  if (perintah == "saran") {
    String p = "[SARAN" + kepala + barisStatus(k.st, k.nilai) + "\n\n";
    String sebab = teksPenyebab(k.masalahRH, k.masalahSuhu);
    if (sebab.length() > 0) p += "Penyebab: " + sebab + "\n\n";
    return p + "Saran: " + buatSaran(k.masalahRH, k.masalahSuhu, kelembapanAbsolut(k.suhu, k.rh),
                                     kelembapanAbsolut(k.suhuLuar, k.rhLuar));
  }
  // prediksi
  String p = "[PREDIKSI" + kepala + barisStatus(k.st, k.nilai) + "\n\n";
  if (!k.trenSiap) return p + "Data tren belum cukup. Tunggu sekitar 1 menit setelah alat menyala.";
  if (k.st == 2) p += "Ruangan sudah BAHAYA sekarang.\n\n";
  else if (k.prediksi > 0) p += "Perkiraan: masuk BAHAYA dalam sekitar " + String(k.prediksi) +
                                " menit jika tren sekarang berlanjut.\n\n";
  else if (k.prediksiDipastikan) p += "Ada tanda menuju BAHAYA, sedang dipastikan (perlu bertahan 1 menit).\n\n";
  else p += "Tidak ada tanda akan masuk BAHAYA dalam " + String(MENIT_PREDIKSI) + " menit ke depan.\n\n";
  p += "Tren 1 menit terakhir:\n";
  p += "Kelembapan " + arahTren(k.lajuRH, "%") + "\n";
  p += "Suhu " + arahTren(k.lajuSuhu, " C");
  return p;
}

// Mengambil angka setelah kunci JSON, misalnya "update_id":123 atau "id":-100123 (grup)
String ambilAngka(const String& json, const char* kunci) {
  int i = json.indexOf(kunci);
  if (i < 0) return "";
  i += strlen(kunci);
  int awal = i;
  while (i < (int)json.length() && (isdigit((unsigned char)json[i]) || json[i] == '-')) i++;
  return json.substring(awal, i);
}

// Mengambil teks setelah kunci JSON sampai tanda petik penutup, misalnya "text":"/suhu"
String ambilTeks(const String& json, const char* kunci) {
  int i = json.indexOf(kunci);
  if (i < 0) return "";
  i += strlen(kunci);
  String hasil;
  while (i < (int)json.length() && json[i] != '"') {
    if (json[i] == '\\' && i + 1 < (int)json.length()) i++;   // karakter yang di-escape
    hasil += json[i++];
  }
  return hasil;
}

void tugasPerintah(void*) {
  bool siap = false, menuTerpasang = false;
  unsigned long cobaMenu = 0;
  long long offset = 0;
  // Tunggu pesan MENYALA dan status pertama dari loop() terkirim dulu, supaya saat
  // menyala tidak ada dua koneksi ke Telegram sekaligus.
  catatTahap(JEJAK_PERINTAH, TAHAP_MENUNGGU);
  vTaskDelay(pdMS_TO_TICKS(15000));
  for (;;) {
    catatTahap(JEJAK_PERINTAH, TAHAP_OLAH);
    if (tokenKosong() || WiFi.status() != WL_CONNECTED) {
      catatTahap(JEJAK_PERINTAH, TAHAP_MENUNGGU);
      vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }
    String jawaban;
    // Menu "/" di Telegram. Kalau gagal dicoba lagi tiap 1 menit, perintah tetap bisa diketik.
    if (!menuTerpasang && (cobaMenu == 0 || millis() - cobaMenu >= 60000)) {
      cobaMenu = millis();
      int kodeMenu = mintaTelegram("setMyCommands?commands=" + urlEncode(MENU_PERINTAH), nullptr, 5000,
                                   JEJAK_PERINTAH);
      Serial.printf("[PERINTAH] Pasang menu /: kode HTTP %d\r\n", kodeMenu);
      menuTerpasang = kodeMenu == 200;
    }
    if (!siap) {
      // Lewati pesan lama yang dikirim saat alat mati, supaya alat tidak menjawab perintah basi.
      if (mintaTelegram("getUpdates?offset=-1&limit=1&timeout=0", &jawaban, 5000, JEJAK_PERINTAH) != 200) {
        catatTahap(JEJAK_PERINTAH, TAHAP_MENUNGGU);
        vTaskDelay(pdMS_TO_TICKS(10000));
        continue;
      }
      String id = ambilAngka(jawaban, "\"update_id\":");
      offset = id.length() ? atoll(id.c_str()) + 1 : 0;
      siap = true;
      Serial.println("[PERINTAH] Siap menerima perintah bot");
      continue;
    }
    char teksOffset[24];
    snprintf(teksOffset, sizeof(teksOffset), "%lld", offset);   // update_id bisa melebihi batas long
    int kode = mintaTelegram(String("getUpdates?timeout=25&limit=1&offset=") + teksOffset +
                             "&allowed_updates=%5B%22message%22%5D", &jawaban, 30000, JEJAK_PERINTAH);
    if (kode != 200) {
      Serial.printf("[PERINTAH] Gagal mengambil pesan baru: kode HTTP %d, dicoba lagi 5 detik\r\n", kode);
      catatTahap(JEJAK_PERINTAH, TAHAP_MENUNGGU);
      vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }
    String id = ambilAngka(jawaban, "\"update_id\":");
    if (id.length() == 0) continue;            // 25 detik tanpa pesan baru
    offset = atoll(id.c_str()) + 1;
    String chat = ambilAngka(jawaban, "\"chat\":{\"id\":");
    String teks = ambilTeks(jawaban, "\"text\":\"");
    if (chat != String(CHAT_ID)) {
      Serial.println("[PERINTAH] Pesan dari chat lain, diabaikan");
      continue;
    }
    if (teks.length() == 0) continue;           // misalnya stiker atau foto
    Serial.println("[PERINTAH] Diterima: " + teks);
    String balasan = jawabPerintah(teks);
    tampilkanPesan(balasan);
    hasilDariKode(mintaTelegram(metodeKirim(balasan), nullptr, 5000, JEJAK_PERINTAH));
  }
}

// ---------- Kirim data ke web ----------
// Tiap 1 menit data terakhir dikirim ke web (web/ di Vercel) supaya bisa dilihat di HP
// lewat QR di bawah LCD. Berjalan di core 0 seperti tugasPerintah, jadi loop() tidak
// tertahan saat internet lambat. Status, penyebab, dan saran dikirim apa adanya supaya
// isinya sama dengan LCD dan bot.
const unsigned long INTERVAL_WEB = 60000;   // ms

String jsonTeks(const String& s) {
  String hasil = "\"";
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { hasil += '\\'; hasil += c; }
    else if ((unsigned char)c < 0x20) hasil += ' ';
    else hasil += c;
  }
  return hasil + "\"";
}

String jsonAngka(float x, int desimal) { return isnan(x) ? "null" : String(x, desimal); }

String buatJsonWeb(const Keadaan& k) {
  float ahLuar = kelembapanAbsolut(k.suhuLuar, k.rhLuar);
  String j = "{";
  j += "\"rh\":" + jsonAngka(k.rh, 1);
  j += ",\"suhu\":" + jsonAngka(k.suhu, 1);
  j += ",\"rhLuar\":" + jsonAngka(k.rhLuar, 1);
  j += ",\"suhuLuar\":" + jsonAngka(k.suhuLuar, 1);
  j += ",\"status\":" + String(k.st);
  j += ",\"penyebab\":" + jsonTeks(teksPenyebab(k.masalahRH, k.masalahSuhu));
  j += ",\"saran\":" + jsonTeks(buatSaran(k.masalahRH, k.masalahSuhu, kelembapanAbsolut(k.suhu, k.rh), ahLuar));
  j += ",\"prediksi\":" + String(k.prediksi);
  j += String(",\"prediksiDipastikan\":") + (k.prediksiDipastikan ? "true" : "false");
  j += String(",\"trenSiap\":") + (k.trenSiap ? "true" : "false");
  j += ",\"lajuRH\":" + String(k.lajuRH, 3);
  j += ",\"lajuSuhu\":" + String(k.lajuSuhu, 3);
  j += String(",\"dalamGagal\":") + (k.dalamGagal ? "true" : "false");
  j += ",\"nyala\":" + String(millis() / 1000);
  j += ",\"rssi\":" + String(WiFi.RSSI());
  // Untuk melacak gangguan dari jauh: restart sejak listrik menyala dan gagal kirim sejak menyala
  j += ",\"restart\":" + String(jejakRTC.jumlahRestart);
  j += ",\"restartWatchdog\":" + String(jejakRTC.restartWatchdog);
  j += ",\"gagalWeb\":" + String(gagalWeb);
  j += ",\"kodeGagalWeb\":" + String(kodeGagalWeb);
  j += ",\"gagalBot\":" + String(gagalBot);
  j += ",\"kodeGagalBot\":" + String(kodeGagalBot);
  j += ",\"kirimWebTerlama\":" + String(kirimWebTerlama / 1000.0f, 1);
  return j + "}";
}

int kirimWeb(const String& isi) {
  catatTahap(JEJAK_WEB, TAHAP_SAMBUNG);
  WiFiClientSecure klien;
  // Sertifikat server diperiksa dengan daftar CA bawaan (Mozilla), supaya alat menolak
  // server palsu dan token atau kunci tidak terkirim ke penyadap di WiFi.
  klien.useBuiltinCACertBundle();
  klien.setHandshakeTimeout(10);   // detik
  HTTPClient http;
  http.setConnectTimeout(5000);    // ms
  http.setTimeout(5000);
  http.begin(klien, String(WEB_URL) + "/api/kirim");
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + WEB_KUNCI);
  int kode = http.POST(isi);
  catatTahap(JEJAK_WEB, TAHAP_TUTUP);
  http.end();
  return kode;
}

void tugasWeb(void*) {
  catatTahap(JEJAK_WEB, TAHAP_MENUNGGU);
  vTaskDelay(pdMS_TO_TICKS(20000));   // tunggu pembacaan pertama dan pesan MENYALA
  for (;;) {
    catatTahap(JEJAK_WEB, TAHAP_OLAH);
    unsigned long mulai = millis();
    Keadaan k = salinKeadaan();
    if (WiFi.status() == WL_CONNECTED && k.ada) {
      unsigned long mulaiKirim = millis();
      int kode = kirimWeb(buatJsonWeb(k));
      catatTahap(JEJAK_WEB, TAHAP_OLAH);
      unsigned long lamaKirim = millis() - mulaiKirim;
      if (lamaKirim > kirimWebTerlama) kirimWebTerlama = lamaKirim;
      if (kode != 200) { gagalWeb++; kodeGagalWeb = kode; }
      // 401 = WEB_KUNCI tidak sama dengan KUNCI_ALAT di Vercel
      Serial.printf("[WEB] Kirim data: kode HTTP %d, sisa memori %u byte\r\n", kode, ESP.getFreeHeap());
    }
    unsigned long lama = millis() - mulai;
    catatTahap(JEJAK_WEB, TAHAP_MENUNGGU);
    vTaskDelay(pdMS_TO_TICKS(lama < INTERVAL_WEB - 5000 ? INTERVAL_WEB - lama : 5000));
  }
}

// ---------- Output lokal ----------
void setLED(int st) {
  digitalWrite(PIN_LED_HIJAU, st == 0);
  digitalWrite(PIN_LED_KUNING, st == 1);
  digitalWrite(PIN_LED_MERAH, st == 2);
}

// Buzzer hanya untuk gangguan alat, bukan untuk status ruangan (BAHAYA lewat LED, LCD, dan bot).
// Jumlah bip = kode gangguan, misalnya 3 bip = WiFi putus. Diulang tiap ULANG_KODE_BIP.
void aturBuzzer(int kode) {
  static int kodeTerakhir = 0;
  static unsigned long mulai = 0, panggilTerakhir = 0;
  unsigned long sekarang = millis();
  // Kode baru, atau program sempat tertahan (misalnya mengirim pesan): hitungan bip diulang
  // dari awal supaya jumlahnya tidak salah dengar.
  if (kode != kodeTerakhir || sekarang - panggilTerakhir > 300 || sekarang - mulai >= ULANG_KODE_BIP) mulai = sekarang;
  kodeTerakhir = kode;
  panggilTerakhir = sekarang;

  unsigned long lama = sekarang - mulai;
  bool bunyi = lama < kode * 400UL && lama % 400 < 200;   // bunyi 0,2 detik, diam 0,2 detik
  if (!bunyi) matikanBuzzer();
  else if (!buzzerNyala) { tone(PIN_BUZZER, 1000); buzzerNyala = true; }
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
    case ESP_RST_TASK_WDT: return "watchdog, program sempat macet 1 menit";
    case ESP_RST_INT_WDT:  return "watchdog interupsi, program macet sesaat dengan interupsi mati";
    case ESP_RST_WDT:      return "watchdog, program sempat macet";
    case ESP_RST_BROWNOUT: return "tegangan listrik turun, periksa adaptor";
    default:               return "tidak diketahui";
  }
}

bool restartKarenaMacet(esp_reset_reason_t alasan) {
  return alasan == ESP_RST_PANIC || alasan == ESP_RST_INT_WDT ||
         alasan == ESP_RST_TASK_WDT || alasan == ESP_RST_WDT;
}

// Dipanggil paling awal di setup(). Jejak sebelum restart disalin untuk pesan MENYALA,
// lalu dikosongkan untuk dipakai lagi. Saat listrik baru menyala isi memori RTC acak,
// jadi diisi ulang dari nol.
void siapkanJejak() {
  esp_reset_reason_t alasan = esp_reset_reason();
  if (jejakRTC.tanda == TANDA_JEJAK && alasan != ESP_RST_POWERON) {
    jejakLalu = jejakRTC;
    jejakLaluAda = true;
    jejakRTC.jumlahRestart++;
    if (alasan == ESP_RST_TASK_WDT || alasan == ESP_RST_INT_WDT || alasan == ESP_RST_WDT)
      jejakRTC.restartWatchdog++;
  } else {
    memset(&jejakRTC, 0, sizeof(jejakRTC));
    jejakRTC.tanda = TANDA_JEJAK;
  }
  for (int b = 0; b < JUMLAH_BAGIAN; b++) { jejakRTC.tahap[b] = TAHAP_KOSONG; jejakRTC.waktuTahap[b] = 0; }
  jejakRTC.waktuWatchdog = 0;
  jejakRTC.macet[0] = 0;
  catatTahap(JEJAK_LOOP, TAHAP_MENYALA);
}

// Bagian pesan MENYALA setelah restart karena watchdog atau error: tugas yang tidak
// merespons (dari watchdog) dan tahap terakhir tiap bagian beserta lamanya. Tahap yang
// bukan "menunggu" dan sudah sekitar 60 detik = bagian yang macet.
String teksJejak() {
  if (!jejakLaluAda || !restartKarenaMacet(esp_reset_reason())) return "";
  // Saat restart = saat watchdog terpicu, atau catatan tahap paling akhir
  uint32_t saat = jejakLalu.waktuWatchdog;
  for (int b = 0; b < JUMLAH_BAGIAN; b++) if (jejakLalu.waktuTahap[b] > saat) saat = jejakLalu.waktuTahap[b];
  String t = "\n\nSebelum restart (menyala " + teksLama(saat) + "):";
  jejakLalu.macet[sizeof(jejakLalu.macet) - 1] = 0;
  String macet = jejakLalu.macet;
  if (macet.length()) {
    String nama = "";
    if (macet.indexOf("loopTask") >= 0) nama += "program utama (loopTask)";
    if (macet.indexOf("IDLE0") >= 0)
      nama += String(nama.length() ? ", " : "") + "core 0 tidak sempat istirahat (IDLE0)";
    if (nama.length() == 0) { macet.trim(); nama = macet; }
    t += "\nTidak merespons: " + nama;
  }
  for (int b = 0; b < JUMLAH_BAGIAN; b++) {
    uint8_t tahap = jejakLalu.tahap[b];
    t += String("\n") + NAMA_BAGIAN[b] + ": " + (tahap < JUMLAH_TAHAP ? NAMA_TAHAP[tahap] : "tidak diketahui");
    if (tahap != TAHAP_KOSONG && tahap < JUMLAH_TAHAP && saat >= jejakLalu.waktuTahap[b])
      t += ", " + String((saat - jejakLalu.waktuTahap[b]) / 1000) + " detik";
  }
  t += "\nRestart sejak listrik menyala: " + String(jejakRTC.jumlahRestart) + " kali (watchdog " +
       String(jejakRTC.restartWatchdog) + ")";
  return t;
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
// status, angka, dalam dan luar, arti AMAN, WASPADA, BAHAYA (teks berjalan), saran (jika
// tidak AMAN), prediksi (jika ada), sensor luar (jika gagal).
const int MAKS_HALAMAN = 9;
char isiHalaman[MAKS_HALAMAN][2][17];
const char* teksJalan[MAKS_HALAMAN];   // baris 2 berupa teks berjalan, nullptr = teks biasa
int jumlahHalaman = 0;        // 0 = layar sedang dipakai pesan khusus (sensor gagal)
int halamanSekarang = 0;
unsigned long waktuGantiHalaman = 0;
bool tombolDitahan = false;   // hitung mundur restart sedang tampil, halaman jangan ditimpa
int stDitampilkan = -1;       // status di halaman saat ini, -1 = mulai lagi dari halaman status

// Teks berjalan di baris 2 halaman arti status. AMAN memakai batas Permenkes 48/2016
// (dasar aturan fuzzy). Batas BAHAYA dihitung dari fuzzy: kelembapan di atas 73,4%
// (semua suhu), atau suhu di atas 27,2 C saat kelembapan masuk kering atau tinggi.
// Spasi di akhir = jeda sebelum teks diulang. Halaman tampil sampai satu putaran penuh.
const char* JALAN_AMAN = "suhu 23-26 C dan kelembapan 40-60%    ";
const char* JALAN_WASPADA = "di luar batas aman, tapi belum bahaya    ";
const char* JALAN_BAHAYA = "kelembapan >73%, atau suhu >27 C saat udara kering/lembap    ";
const unsigned long LANGKAH_JALAN = 300;   // ms per geser satu huruf
int posisiJalan = 0;
unsigned long waktuJalan = 0;

void tulisBarisJalan(const char* teks) {
  int n = strlen(teks);
  char b[17];
  for (int i = 0; i < 16; i++) b[i] = teks[(posisiJalan + i) % n];
  b[16] = '\0';
  lcd->setCursor(0, 1);
  lcd->print(b);
}

// Dipanggil terus dari loop(): geser teks satu huruf tiap LANGKAH_JALAN
void aturTeksJalan() {
  if (jumlahHalaman == 0 || tombolDitahan || halamanSekarang >= jumlahHalaman) return;
  const char* teks = teksJalan[halamanSekarang];
  if (teks == nullptr || millis() - waktuJalan < LANGKAH_JALAN) return;
  waktuJalan = millis();
  posisiJalan = (posisiJalan + 1) % strlen(teks);
  tulisBarisJalan(teks);
}

void tambahHalaman(const char* baris1, const char* baris2) {
  if (jumlahHalaman >= MAKS_HALAMAN) return;
  snprintf(isiHalaman[jumlahHalaman][0], 17, "%s", baris1);
  snprintf(isiHalaman[jumlahHalaman][1], 17, "%s", baris2);
  teksJalan[jumlahHalaman] = nullptr;
  jumlahHalaman++;
}

void tambahHalamanJalan(const char* baris1, const char* teks) {
  if (jumlahHalaman >= MAKS_HALAMAN) return;
  tambahHalaman(baris1, "");
  teksJalan[jumlahHalaman - 1] = teks;
}

void tulisHalaman() {
  if (jumlahHalaman == 0 || tombolDitahan) return;
  if (halamanSekarang >= jumlahHalaman) halamanSekarang = 0;
  // Halaman ditulis ulang tiap pembacaan sensor (2 detik): teks berjalan hanya diulang
  // dari awal saat halamannya baru dibuka, bukan setiap ditulis ulang.
  static int halamanTerakhir = -1;
  if (halamanSekarang != halamanTerakhir) { posisiJalan = 0; waktuJalan = millis(); }
  halamanTerakhir = halamanSekarang;
  if (teksJalan[halamanSekarang] != nullptr) {
    tulisLCD(isiHalaman[halamanSekarang][0], "");
    tulisBarisJalan(teksJalan[halamanSekarang]);
  } else {
    tulisLCD(isiHalaman[halamanSekarang][0], isiHalaman[halamanSekarang][1]);
  }
}

void susunHalaman(int st, float rh, float suhu, int masalahRH, int masalahSuhu,
                  int nomorSaran, int prediksi, float rhLuar, float suhuLuar) {
  bool luarGagal = isnan(rhLuar);
  char b1[17], b2[17];
  jumlahHalaman = 0;

  // 1) Status dan penyebabnya
  const char* judul[3] = {"Udara: AMAN", "Udara: WASPADA", "Udara: BAHAYA!"};
  const char* sebab = "Ruangan nyaman";
  if (st > 0) {
    bool lembap = masalahRH == RH_LEMBAP, kering = masalahRH == RH_KERING;
    bool panas = masalahSuhu == SUHU_PANAS, dingin = masalahSuhu == SUHU_DINGIN;
    if (lembap && panas) sebab = "Panas & lembap";
    else if (lembap && dingin) sebab = "Dingin & lembap";
    else if (kering && panas) sebab = "Panas & kering";
    else if (kering && dingin) sebab = "Dingin & kering";
    else if (lembap) sebab = "Terlalu lembap";
    else if (kering) sebab = "Terlalu kering";
    else if (panas) sebab = "Terlalu panas";
    else if (dingin) sebab = "Terlalu dingin";
    else sebab = "Periksa ruangan";
  }
  tambahHalaman(judul[st], sebab);

  // 2) Angka sensor
  snprintf(b1, sizeof(b1), "Kelembapan:%4.0f%%", rh);
  snprintf(b2, sizeof(b2), "Suhu:%7.1f C", suhu);
  tambahHalaman(b1, b2);

  // 3) Dalam dan luar berdampingan. Sensor luar gagal: ditulis "--", bukan angka lama
  snprintf(b1, sizeof(b1), "Dalam %3.0f%% %4.1fC", rh, suhu);
  if (luarGagal) snprintf(b2, sizeof(b2), "Luar    --");
  else snprintf(b2, sizeof(b2), "Luar  %3.0f%% %4.1fC", rhLuar, suhuLuar);
  tambahHalaman(b1, b2);

  // 4) Arti tiap status, baris 2 berupa teks berjalan (permintaan Zacky 28 Des)
  tambahHalamanJalan("AMAN jika:", JALAN_AMAN);
  tambahHalamanJalan("WASPADA jika:", JALAN_WASPADA);
  tambahHalamanJalan("BAHAYA jika:", JALAN_BAHAYA);

  // 5) Saran singkat, sama dengan saran di pesan bot
  if (st > 0) tambahHalaman(DAFTAR_SARAN[nomorSaran].lcd1, DAFTAR_SARAN[nomorSaran].lcd2);

  // 6) Prediksi, paling lama 30 menit (dibatasi 2 digit supaya muat)
  if (prediksi > 0) {
    snprintf(b2, sizeof(b2), "dalam ~%d menit", prediksi > 99 ? 99 : prediksi);
    tambahHalaman("Awas! BAHAYA", b2);
  }

  // 7) Sensor luar gagal: ditulis supaya tidak gagal diam-diam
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
  unsigned long lama = GANTI_HALAMAN;
  if (halamanSekarang < jumlahHalaman && teksJalan[halamanSekarang] != nullptr) {
    // tunggu teks berjalan selesai satu putaran
    unsigned long putaran = strlen(teksJalan[halamanSekarang]) * LANGKAH_JALAN;
    if (putaran > lama) lama = putaran;
  }
  if (jumlahHalaman == 0 || millis() - waktuGantiHalaman < lama) return;
  waktuGantiHalaman = millis();
  halamanSekarang = (halamanSekarang + 1) % jumlahHalaman;
  tulisHalaman();
}

// Layar loading saat menyala: judul tahap di baris 1, bar persen di baris 2,
// misalnya "[#####     ] 50%". Karakter 0xFF = kotak penuh di LCD HD44780.
void tulisLoading(const char* judul, int persen) {
  if (persen > 100) persen = 100;
  char b2[17];
  int isi = persen / 10;
  b2[0] = '[';
  for (int i = 0; i < 10; i++) b2[1 + i] = (i < isi) ? (char)0xFF : ' ';
  b2[11] = ']';
  snprintf(b2 + 12, 5, "%3d%%", persen);
  tulisLCD(judul, b2);
}

// DHT22 mengirim hasil pengukuran sebelumnya, jadi bacaan pertama setelah menyala
// bisa basi. Bacaan pertama dibuang, lalu ditunggu lebih dari 2 detik (batas DHT22)
// sebelum bacaan yang dipakai. Selama itu LCD menampilkan loading 70 sampai 100%.
void bacaAwal() {
  dhtDalam.getTempAndHumidity();
  dhtLuar.getTempAndHumidity();
  for (int p = 70; p <= 100; p += 5) {
    tulisLoading("Membaca sensor", p);
    delay(400);
  }
}

// Setelah menyala, angka pertama di LCD naik dari 0 sampai nilai sebenarnya dalam
// sekitar 2 detik (permintaan Zacky 28 Des), supaya tidak langsung muncul misalnya 27 C.
// Hanya tampilan: fuzzy, LED, bot, dan web tetap memakai nilai sebenarnya.
void animasiAngka(float rh, float suhu) {
  const int LANGKAH = 25;
  char b1[17], b2[17];
  for (int i = 0; i <= LANGKAH; i++) {
    float f = (float)i / LANGKAH;
    snprintf(b1, sizeof(b1), "Kelembapan:%4.0f%%", rh * f);
    snprintf(b2, sizeof(b2), "Suhu:%7.1f C", suhu * f);
    tulisLCD(b1, b2);
    delay(80);
  }
  delay(700);   // angka akhir ditahan sebentar sebelum halaman status
}

// Layar dipakai pesan khusus (sensor gagal): rotasi halaman berhenti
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
      setLED(-1);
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
int gagalBeruntun = 0;                 // jumlah gagal baca sensor wajib berturut-turut
bool sensorGagalDilaporkan = false;
float rhLuarTerakhir = NAN, suhuLuarTerakhir = NAN;
unsigned long waktuLuarTerakhir = 0;
unsigned long waktuPrediksiMulai = 0;  // sejak kapan prediksi BAHAYA muncul terus-menerus
int statusDilaporkan = -1;             // status terakhir yang sudah dikirim ke bot
unsigned long waktuStatusMulai = 0;    // sejak kapan status sekarang bertahan

// Judul pesan status yang perlu dikirim ke bot sekarang, atau nullptr jika belum perlu.
// BAHAYA langsung dikirim. WASPADA dan PULIH baru dikirim jika status itu bertahan
// TUNDA_PESAN, supaya kelembapan yang meloncat sebentar di sekitar batas (pintu dibuka,
// orang masuk) tidak mengirim WASPADA dan PULIH bergantian. LED dan LCD tetap langsung
// mengikuti status. Bacaan pertama setelah menyala langsung dikirim, kecuali AMAN
// (cukup lewat pesan MENYALA).
const char* judulPesanStatus(int st, unsigned long lamaBertahan) {
  if (st == statusDilaporkan) return nullptr;
  bool pertama = statusDilaporkan < 0;
  if (!pertama && st != 2 && lamaBertahan < TUNDA_PESAN) return nullptr;
  statusDilaporkan = st;
  if (pertama && st == 0) return nullptr;
  return (st == 2) ? "BAHAYA" : (st == 1) ? "WASPADA" : "PULIH";
}

// Kode gangguan = jumlah bip. Yang paling penting didahulukan, 0 = tidak ada gangguan.
int kodeGangguan() {
  static unsigned long wifiPutusSejak = 0;
  bool tersambung = WiFi.status() == WL_CONNECTED;
  if (tersambung) wifiPutusSejak = 0;
  else if (wifiPutusSejak == 0) wifiPutusSejak = millis();

  if (gagalBeruntun >= GAGAL_TAMPIL_LCD) return 2;                             // DHT22 dalam tidak terbaca
  if (!tersambung && millis() - wifiPutusSejak >= WIFI_PUTUS_BIP) return 3;    // WiFi putus
  if (tersambung && pesanTertunda.length() > 0) return 4;                      // pesan Telegram gagal terkirim
  return 0;
}

void setup() {
  siapkanJejak();
  Serial.begin(115200);
  pinMode(PIN_LED_HIJAU, OUTPUT);
  pinMode(PIN_LED_KUNING, OUTPUT);
  pinMode(PIN_LED_MERAH, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_TOMBOL, INPUT_PULLUP);
  setLED(-1);   // semua LED mati selama menyala dan loading, baru menyala setelah angka tampil

  dhtDalam.setup(PIN_DHT_DALAM, DHTesp::DHT22);
  dhtLuar.setup(PIN_DHT_LUAR, DHTesp::DHT22);

  lcd = new LiquidCrystal_I2C(cariAlamatLCD(), 16, 2);
  lcd->init();
  lcd->backlight();
  tulisLoading("Memulai alat", 0);

  aktifkanWatchdog();

  // Loading 5 sampai 50% selama menunggu WiFi (paling lama 15 detik)
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long mulai = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - mulai < 15000) {
    tulisLoading("Sambung WiFi", 5 + (millis() - mulai) * 45 / 15000);
    delay(250);
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? "WiFi terhubung" : "WiFi gagal, lanjut tanpa bot (dicoba lagi nanti)");
  tulisLoading("Kirim pesan bot", 55);

  String info = String("[MENYALA] ") + NAMA_RUANG + "\n\nSistem mulai memantau.\nPenyebab menyala: " +
                alasanMenyala() + "." + teksJejak() +
                "\n\nKetik /bantuan untuk melihat perintah, misalnya /suhu atau /status.";
  kirimPenting(info);
  tulisLoading("Kirim pesan bot", 70);

  // Tugas perintah bot di core 0 (WiFi juga di core 0, loop() di core 1).
  // Stack 16 KB karena koneksi TLS ke Telegram butuh memori cukup besar.
  xTaskCreatePinnedToCore(tugasPerintah, "perintah", 16384, nullptr, 1, nullptr, 0);
  if (strlen(WEB_URL) > 0) xTaskCreatePinnedToCore(tugasWeb, "web", 12288, nullptr, 1, nullptr, 0);
  else Serial.println("[WEB] WEB_URL belum diisi, data tidak dikirim ke web.");
}

void loop() {
  catatTahap(JEJAK_LOOP, TAHAP_LAYAR);
  aturBuzzer(kodeGangguan());
  aturTombol();
  aturLayar();
  aturTeksJalan();

  if (millis() - waktuBaca < INTERVAL_BACA) return;
  waktuBaca = millis();

  catatTahap(JEJAK_LOOP, TAHAP_WIFI);
  jagaWiFi();
  cobaKirimUlang();

  catatTahap(JEJAK_LOOP, TAHAP_SENSOR);
  static bool bacaanPertama = true;
  if (bacaanPertama) { bacaanPertama = false; bacaAwal(); }

  TempAndHumidity dalam = dhtDalam.getTempAndHumidity();
  TempAndHumidity luar = dhtLuar.getTempAndHumidity();
  catatTahap(JEJAK_LOOP, TAHAP_HITUNG);
  bool gagalDalam = isnan(dalam.humidity) || isnan(dalam.temperature);
  bool gagalLuar = isnan(luar.humidity) || isnan(luar.temperature);

  if (gagalDalam) {
    // Fuzzy butuh kelembapan dan suhu dalam, tanpa itu status tidak bisa dihitung.
    // Gagal sesekali wajar pada sensor asli, jadi baru ditampilkan setelah 3 kali
    // berturut-turut dan dilaporkan ke bot setelah 1 menit.
    gagalBeruntun++;
    Serial.printf("Gagal membaca sensor (ke-%d berturut-turut): DHT dalam (%s)\r\n",
                  gagalBeruntun, dhtDalam.getStatusString());
    if (gagalBeruntun >= GAGAL_TAMPIL_LCD) {
      layarKhusus("Sensor gagal:", "DHT22 dalam");
      setLED(-1);           // status tidak diketahui, semua LED mati
      portENTER_CRITICAL(&kunciKeadaan);
      keadaan.dalamGagal = true;
      portEXIT_CRITICAL(&kunciKeadaan);
    }
    if (gagalBeruntun == GAGAL_LAPOR_BOT) {
      kirimPenting(String("[SENSOR GAGAL] ") + NAMA_RUANG + "\nDHT22 dalam" +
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

  float nilai = hitungFuzzy(rh, suhu);
  int st = statusHisteresis(nilai, statusTerakhir);

  simpanRiwayat(rh, suhu);
  float lajuRH = kemiringan(riwayatRH);      // % per menit
  float lajuSuhu = kemiringan(riwayatSuhu);  // C per menit
  float rhNanti = rh, suhuNanti = suhu;
  int hasilPrediksi = (st != 2) ? menitKeBahaya(rh, suhu, lajuRH, lajuSuhu, rhNanti, suhuNanti) : -1;
  // Di awal tren, data 1 menit terakhir masih bercampur data sebelum tren, jadi laju
  // terhitung terlalu kecil dan perkiraan terlalu lama. Prediksi baru dipakai setelah
  // bertahan PREDIKSI_STABIL, saat seluruh data regresi sudah berisi tren.
  if (hasilPrediksi < 0) waktuPrediksiMulai = 0;
  else if (waktuPrediksiMulai == 0) waktuPrediksiMulai = millis();
  int prediksi = (hasilPrediksi > 0 && millis() - waktuPrediksiMulai >= PREDIKSI_STABIL) ? hasilPrediksi : -1;

  static bool angkaPertama = true;
  if (angkaPertama) { angkaPertama = false; animasiAngka(rh, suhu); }

  setLED(st);
  Serial.printf("RH %.1f%% T %.1fC | Luar %.1f%% %.1fC | fuzzy %.1f %s | laju RH %.2f/mnt suhu %.2f/mnt | prediksi %d mnt\r\n",
                rh, suhu, rhLuar, suhuLuar, nilai, NAMA_STATUS[st],
                fabsf(lajuRH) < 0.005f ? 0.0f : lajuRH,      // supaya tidak tampil "-0.00"
                fabsf(lajuSuhu) < 0.005f ? 0.0f : lajuSuhu, hasilPrediksi);

  int masalahRH, masalahSuhu;
  cariPenyebab(st, rh, suhu, masalahRH, masalahSuhu);
  int nomorSaran = pilihSaran(masalahRH, masalahSuhu, kelembapanAbsolut(suhu, rh),
                              kelembapanAbsolut(suhuLuar, rhLuar));
  susunHalaman(st, rh, suhu, masalahRH, masalahSuhu, nomorSaran, prediksi, rhLuar, suhuLuar);

  // Salinan untuk perintah bot (/suhu, /status, ...)
  Keadaan baru;
  baru.ada = true;
  baru.dalamGagal = false;
  baru.rh = rh; baru.suhu = suhu; baru.rhLuar = rhLuar; baru.suhuLuar = suhuLuar; baru.nilai = nilai;
  baru.st = st; baru.masalahRH = masalahRH; baru.masalahSuhu = masalahSuhu;
  baru.prediksi = prediksi;
  baru.prediksiDipastikan = hasilPrediksi > 0 && prediksi < 0;
  baru.trenSiap = jumlahSampel >= 10;
  baru.lajuRH = lajuRH; baru.lajuSuhu = lajuSuhu;
  baru.adaTertunda = pesanTertunda.length() > 0;
  portENTER_CRITICAL(&kunciKeadaan);
  keadaan = baru;
  portEXIT_CRITICAL(&kunciKeadaan);

  // 1) Status berubah. statusTerakhir langsung ikut (dipakai histeresis), pesan bot
  //    mengikuti judulPesanStatus(): BAHAYA langsung, WASPADA dan PULIH setelah 2 menit.
  if (st != statusTerakhir) { statusTerakhir = st; waktuStatusMulai = millis(); }
  const char* judul = judulPesanStatus(st, millis() - waktuStatusMulai);
  if (judul) {
    kirimPenting(buatPesan(judul, st, nilai, rh, suhu, rhLuar, suhuLuar,
                           masalahRH, masalahSuhu, true, ""));
    if (st == 2) waktuKirimBahaya = millis();
  }
  // 2) Masih BAHAYA, ingatkan ulang
  else if (st == 2 && millis() - waktuKirimBahaya >= ULANG_BAHAYA) {
    kirimPenting(buatPesan("BAHAYA MASIH BERLANGSUNG", st, nilai, rh, suhu, rhLuar, suhuLuar,
                           masalahRH, masalahSuhu, true, ""));
    waktuKirimBahaya = millis();
  }

  // 3) Prediksi akan masuk BAHAYA
  if (prediksi > 0 && (waktuKirimPrediksi == 0 || millis() - waktuKirimPrediksi >= JEDA_PREDIKSI)) {
    int nantiRH, nantiSuhu;
    cariPenyebab(2, rhNanti, suhuNanti, nantiRH, nantiSuhu);
    // Pemicu = faktor yang sedang bergerak ke arah penyebab BAHAYA
    String trenRH = (lajuRH > 0.01f && nantiRH == RH_LEMBAP) ? "kenaikan kelembapan"
                  : (lajuRH < -0.01f && nantiRH == RH_KERING) ? "penurunan kelembapan" : "";
    String trenSuhu = (lajuSuhu > 0.01f && nantiSuhu == SUHU_PANAS) ? "kenaikan suhu"
                    : (lajuSuhu < -0.01f && nantiSuhu == SUHU_DINGIN) ? "penurunan suhu" : "";
    String pemicu = (trenRH.length() && trenSuhu.length()) ? trenRH + " dan " + trenSuhu
                  : trenRH.length() ? trenRH : trenSuhu.length() ? trenSuhu : String("tren sekarang");
    String info = "Prediksi: masuk zona BAHAYA dalam sekitar " + String(prediksi) +
                  " menit jika " + pemicu + " berlanjut";
    kirimTelegram(buatPesan("PERINGATAN DINI", st, nilai, rh, suhu, rhLuar, suhuLuar,
                            nantiRH, nantiSuhu, false, info));
    waktuKirimPrediksi = millis();
  }
}
