// Pengaturan untuk alat asli (bukan simulasi Wokwi).
// Salin file ini menjadi pengaturan_alat.h di folder yang sama, lalu isi.
// pengaturan_alat.h tidak ikut ke GitHub, jadi sandi WiFi dan token bot tidak bocor.

#define WIFI_SSID "NAMA_WIFI"
#define WIFI_PASS "SANDI_WIFI"
#define BOT_TOKEN "ISI_TOKEN_BOT"   // dari @BotFather

// Penerima pesan bot. Isi ID tiap slot, lalu pilih satu di PAKAI_CHAT.
// ID orang didapat dari @userinfobot (orang itu juga harus menekan Start di bot LabGuard).
// ID grup diawali tanda minus, misalnya "-1001234567890".
#define CHAT_ZACKY "ISI_CHAT_ID"
#define CHAT_DOSEN "ISI_CHAT_ID"
#define CHAT_GRUP  "ISI_CHAT_ID"
#define PAKAI_CHAT 1                // 1 = Zacky, 2 = dosen pemegang lab, 3 = grup

#if PAKAI_CHAT == 1
#define CHAT_ID CHAT_ZACKY
#elif PAKAI_CHAT == 2
#define CHAT_ID CHAT_DOSEN
#elif PAKAI_CHAT == 3
#define CHAT_ID CHAT_GRUP
#else
#error "PAKAI_CHAT harus 1, 2, atau 3"
#endif

// Web pemantau untuk HP (folder web/). Kosongkan jika tidak dipakai.
#define WEB_URL   ""                // alamat dari Vercel, misalnya "https://labguard.vercel.app"
#define WEB_KUNCI ""                // kunci acak, sama dengan KUNCI_ALAT di pengaturan Vercel
