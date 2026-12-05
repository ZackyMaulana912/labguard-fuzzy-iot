// Pengaturan untuk alat asli (bukan simulasi Wokwi).
// Salin file ini menjadi pengaturan_alat.h di folder yang sama, lalu isi.
// pengaturan_alat.h tidak ikut ke GitHub, jadi sandi WiFi dan token bot tidak bocor.

#define WIFI_SSID "NAMA_WIFI"
#define WIFI_PASS "SANDI_WIFI"
#define BOT_TOKEN "ISI_TOKEN_BOT"   // dari @BotFather
#define CHAT_ID   "ISI_CHAT_ID"     // dari @userinfobot

// 1 = sensor CO2 MH-Z19B asli: TX sensor ke GPIO16, RX sensor ke GPIO17, VIN ke 5V.
// Jangan diisi 0 di alat asli, karena GPIO34 tidak tersambung ke apa pun dan
// angka CO2 akan acak.
#define PAKAI_MHZ19 1
