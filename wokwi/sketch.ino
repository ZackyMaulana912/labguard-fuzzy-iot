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
const unsigned long JEDA_PREDIKSI   = 600000;   // pesan prediksi paling sering tiap 10 menit
const unsigned long UMUR_DATA_LUAR  = 60000;    // data luar terakhir masih dipakai selama 1 menit
const unsigned long BATAS_WIFI_PUTUS = 30000;   // sambung ulang WiFi jika putus lebih dari 30 detik
const unsigned long WAKTU_WATCHDOG  = 60000;    // ESP32 restart sendiri jika program macet 1 menit
const unsigned long PREDIKSI_STABIL = 60000;    // prediksi dipakai setelah muncul terus selama 1 menit
const unsigned long GANTI_HALAMAN = 3000;     // LCD berganti halaman tiap 3 detik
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

// masalahRH dan masalahSuhu dari cariPenyebab(). tulisPenyebab false untuk pesan
// prediksi, karena pemicunya sudah dijelaskan di baris tambahan.
String buatPesan(const char* judul, int st, float nilai, float rh, float suhu,
                 float rhLuar, float suhuLuar, int masalahRH, int masalahSuhu,
                 bool tulisPenyebab, const String& tambahan) {
  float ahDalam = kelembapanAbsolut(suhu, rh);
  float ahLuar = kelembapanAbsolut(suhuLuar, rhLuar);
  String p = String("[") + judul + "] " + NAMA_RUANG + "\n";
  p += "Status: " + String(NAMA_STATUS[st]) + " (nilai " + String(nilai, 0) + ")\n";
  p += "Dalam: " + String(rh, 0) + "%, " + String(suhu, 1) + " C\n";
  if (isnan(rhLuar)) p += "Luar : tidak terbaca\n";
  else p += "Luar : " + String(rhLuar, 0) + "%, " + String(suhuLuar, 1) + " C\n";
  if (tulisPenyebab) {
    bool lembap = masalahRH == RH_LEMBAP, kering = masalahRH == RH_KERING;
    bool panas = masalahSuhu == SUHU_PANAS, dingin = masalahSuhu == SUHU_DINGIN;
    if (lembap && panas) p += "Penyebab: ruangan panas dan lembap, terasa gerah dan komputer mudah kepanasan\n";
    else if (lembap && dingin) p += "Penyebab: ruangan dingin dan lembap, risiko embun pada perangkat\n";
    else if (kering && panas) p += "Penyebab: ruangan panas dan kering, AC kemungkinan tidak mendinginkan\n";
    else if (kering && dingin) p += "Penyebab: ruangan dingin dan kering, risiko listrik statis pada komputer\n";
    else if (lembap) p += "Penyebab: kelembapan tinggi, risiko embun dan korosi pada komputer\n";
    else if (kering) p += "Penyebab: udara terlalu kering, risiko listrik statis pada komputer\n";
    else if (panas) p += "Penyebab: suhu terlalu panas, tidak nyaman dan komputer mudah kepanasan\n";
    else if (dingin) p += "Penyebab: suhu terlalu dingin, tidak nyaman dan boros listrik AC\n";
  }
  if (tambahan.length() > 0) p += tambahan + "\n";
  p += "Saran: " + buatSaran(masalahRH, masalahSuhu, ahDalam, ahLuar);
  return p;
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
// status, angka, dalam dan luar, saran (jika tidak AMAN), prediksi (jika ada), sensor luar (jika gagal).
const int MAKS_HALAMAN = 6;
char isiHalaman[MAKS_HALAMAN][2][17];
int jumlahHalaman = 0;        // 0 = layar sedang dipakai pesan khusus (sensor gagal)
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

  // 4) Saran singkat, sama dengan saran di pesan bot
  if (st > 0) tambahHalaman(DAFTAR_SARAN[nomorSaran].lcd1, DAFTAR_SARAN[nomorSaran].lcd2);

  // 5) Prediksi, paling lama 30 menit (dibatasi 2 digit supaya muat)
  if (prediksi > 0) {
    snprintf(b2, sizeof(b2), "dalam ~%d menit", prediksi > 99 ? 99 : prediksi);
    tambahHalaman("Awas! BAHAYA", b2);
  }

  // 6) Sensor luar gagal: ditulis supaya tidak gagal diam-diam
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
  Serial.begin(115200);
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
  kirimPenting(info);
}

void loop() {
  aturBuzzer(kodeGangguan());
  aturTombol();
  aturLayar();

  if (millis() - waktuBaca < INTERVAL_BACA) return;
  waktuBaca = millis();

  jagaWiFi();
  cobaKirimUlang();

  TempAndHumidity dalam = dhtDalam.getTempAndHumidity();
  TempAndHumidity luar = dhtLuar.getTempAndHumidity();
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

  // 1) Status berubah
  if (st != statusTerakhir) {
    if (statusTerakhir != -1 || st != 0) {
      const char* judul = (st == 2) ? "BAHAYA" : (st == 1) ? "WASPADA" : "PULIH";
      kirimPenting(buatPesan(judul, st, nilai, rh, suhu, rhLuar, suhuLuar,
                             masalahRH, masalahSuhu, true, ""));
    }
    if (st == 2) waktuKirimBahaya = millis();
    statusTerakhir = st;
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
    String info = "Prediksi: masuk zona BAHAYA dalam sekitar " + String((float)prediksi, 0) +
                  " menit jika " + pemicu + " berlanjut";
    kirimTelegram(buatPesan("PERINGATAN DINI", st, nilai, rh, suhu, rhLuar, suhuLuar,
                            nantiRH, nantiSuhu, false, info));
    waktuKirimPrediksi = millis();
  }
}
