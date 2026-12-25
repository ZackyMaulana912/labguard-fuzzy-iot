# Web LabGuard

Halaman HP untuk melihat kondisi lab komputer secara langsung. Alamatnya dibuat QR dan
ditempel di bawah LCD alat. Peringatan Telegram tetap khusus untuk dosen pemegang lab.

Cara kerja:

1. Alat (ESP32) mengirim data tiap 1 menit ke `POST /api/kirim` dengan kunci rahasia
   `KUNCI_ALAT` di header `Authorization: Bearer ...`.
2. Data terakhir dan riwayat 24 jam (1.440 titik) disimpan di Upstash Redis.
3. Halaman membaca `GET /api/terkini` tiap 30 detik dan `GET /api/riwayat` tiap 5 menit.
   Jawaban disimpan sebentar di CDN Vercel (15 dan 60 detik), jadi berapa pun orang yang
   membuka halaman, Redis tetap dibaca paling sering beberapa kali per menit.

Status, penyebab, dan saran dihitung di alat (fuzzy) lalu dikirim apa adanya, jadi isi web
selalu sama dengan LCD dan bot. Nilai fuzzy tidak ditampilkan, sama seperti bot.

Pengaman: kiriman tanpa kunci atau kunci salah ditolak (401), dan kiriman yang benar pun
paling banyak 1 tiap 20 detik (429), supaya data palsu tidak bisa membanjiri grafik
seandainya kunci bocor. Alat memeriksa sertifikat HTTPS dengan daftar CA bawaan ESP32.

Pemakaian Upstash gratis: alat 4 perintah per menit (sekitar 175 ribu per bulan), halaman
paling banyak sekitar 130 ribu per bulan berkat CDN. Batas gratis 500 ribu per bulan.

## Coba di komputer sendiri

```bash
cd web
npm install
echo 'KUNCI_ALAT=kunci-uji-lokal-1234567890' > .env.local
npx next dev -H 127.0.0.1 -p 3311
```

Tanpa Redis, data disimpan di memori (hilang saat server dimatikan). Kirim data contoh:

```bash
curl -X POST http://127.0.0.1:3311/api/kirim \
  -H "Authorization: Bearer kunci-uji-lokal-1234567890" \
  -d '{"rh":65,"suhu":33.4,"rhLuar":65,"suhuLuar":33.5,"status":2,"penyebab":"ruangan panas dan lembap","saran":"Turunkan suhu AC.","prediksi":-1,"prediksiDipastikan":false,"trenSiap":true,"lajuRH":0.1,"lajuSuhu":0,"dalamGagal":false,"nyala":60,"rssi":-60}'
```

## Pasang di Vercel

1. `npx vercel login`, lalu dari folder `web/`: `npx vercel link` (buat proyek baru).
2. Di dasbor Vercel, buka proyeknya, menu Storage, pilih Upstash Redis (paket gratis),
   lalu sambungkan ke proyek. Vercel otomatis mengisi `KV_REST_API_URL` dan `KV_REST_API_TOKEN`.
3. Buat kunci acak dan simpan sebagai `KUNCI_ALAT` (Production):
   `openssl rand -hex 24 | npx vercel env add KUNCI_ALAT production`
4. `npx vercel deploy --prod`.
5. Isi `WEB_URL` (alamat dari Vercel, tanpa `/` di akhir) dan `WEB_KUNCI` (kunci yang sama)
   di `wokwi/pengaturan_alat.h`, lalu upload ulang ke alat. Serial Monitor akan menulis
   `[WEB] Kirim data: kode HTTP 200` tiap 1 menit.

Keterbatasan: kunci tersimpan di memori ESP32, jadi orang yang membongkar kotak bisa
membacanya. Jika curiga bocor, ganti `KUNCI_ALAT` di Vercel dan `WEB_KUNCI`, lalu upload
ulang. Halaman bersifat terbuka untuk siapa saja yang punya alamatnya; isinya hanya
kelembapan dan suhu ruangan.
