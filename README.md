# labguard-fuzzy-iot

Sistem Peringatan Dini Kelembapan dan CO2 Lab Komputer

Sistem membaca kelembapan dan CO2 di lab komputer, menilai kondisi ruangan dengan fuzzy logic (Aman, Waspada, Bahaya), memprediksi kapan ruangan masuk zona bahaya, lalu mengirim peringatan lewat bot Telegram. Sensor di luar ruangan dipakai untuk membandingkan kelembapan, supaya saran yang dikirim tepat (buka pintu atau justru tahan pintu tertutup).

![Diagram blok sistem](drawio/diagram_blok.png)

## Isi folder

| File | Dibuka di | Fungsi |
|---|---|---|
| `wokwi/sketch.ino` | Wokwi | Kode ESP32 (dipakai untuk simulasi dan alat asli) |
| `wokwi/diagram.json` | Wokwi | Rangkaian komponen |
| `wokwi/libraries.txt` | Wokwi | Daftar library |
| `wokwi/compile.sh`, `wokwi/wokwi.toml` | Antigravity / VS Code | Compile dan jalankan simulasi Wokwi dari aplikasi di komputer |
| `wokwi/pengaturan_alat.contoh.h` | Editor teks | Contoh pengaturan untuk alat asli (WiFi, token bot, sensor CO2) |
| `wokwi/upload.sh` | Terminal | Compile dan upload ke ESP32 asli |
| `drawio/rancangan_sistem.drawio` | draw.io | Diagram blok dan flowchart (2 halaman) |
| `drawio/diagram_blok.png` | | Gambar diagram blok (ekspor dari file draw.io) |
| `python/fuzzy_kelas.py` | Terminal / VS Code | Uji fuzzy, grafik untuk laporan |
| `python/output/` | | Grafik fungsi keanggotaan, permukaan fuzzy, tabel uji |
| `tools/cek_fuzzy.py` | Terminal | Memastikan fuzzy di ESP32 sama dengan versi Python |

## Yang perlu di-download

Wajib: tidak ada. Wokwi dan draw.io jalan di browser.

Opsional:
1. Telegram di HP (kalau mau pesan bot benar-benar masuk).
2. draw.io Desktop untuk Mac (versi offline, gratis), atau pakai app.diagrams.net di browser.
3. Python 3 (python.org). Hanya perlu kalau mau membuat ulang grafik fuzzy. Grafiknya sudah ada di `python/output/`. Library dipasang di `.venv` khusus proyek ini (folder `python/.venv`, tidak ikut ke GitHub), supaya tidak bentrok dengan proyek lain. Jalankan dari folder repo:

   ```bash
   python3 -m venv python/.venv
   python/.venv/bin/pip install scikit-fuzzy numpy scipy networkx matplotlib
   python/.venv/bin/python python/fuzzy_kelas.py   # tabel uji + grafik ke python/output/
   python/.venv/bin/python tools/cek_fuzzy.py      # cek fuzzy ESP32 sama dengan Python (butuh g++)
   ```

   Dua baris pertama cukup sekali saja. `g++` di Mac didapat dari `xcode-select --install`.
4. arduino-cli, untuk simulasi di Antigravity/VS Code dan untuk upload ke alat asli (lihat bagian di bawah).

## Langkah 1: Jalankan demo di Wokwi

1. Buka wokwi.com, login (gratis), pilih New Project lalu ESP32.
2. Tab `sketch.ino`: hapus isinya, tempel isi `wokwi/sketch.ino`.
3. Tab `diagram.json`: hapus isinya, tempel isi `wokwi/diagram.json`.
4. Buka Library Manager (ikon buku), tambahkan `DHT sensor library for ESPx` dan `LiquidCrystal I2C`.
5. Klik tombol Play hijau.

Cara demo:
Letak komponen di rangkaian: sensor CO2 (potensiometer), tombol, LED, dan buzzer di kiri ESP32; LCD di kanan atas; DHT22 dalam di bawah kanan ESP32, dan DHT22 luar sengaja dipisah lebih jauh di pojok kanan bawah karena nanti dipasang di luar ruangan. Tiap komponen diletakkan di sisi pin yang dipakainya, jadi kabelnya tidak menyeberangi papan ESP32. Kabel hitam GND, merah 3,3V, oranye 5V. LED dan DHT22 sengaja dipasang terbalik (kaki di atas) supaya kabelnya pendek.

- Klik DHT22 kanan bawah yang lebih dekat ke ESP32 (dalam ruang) untuk mengatur kelembapan, misalnya naikkan ke 80% (Bahaya) atau turunkan ke 30% (udara terlalu kering, Waspada).
- Geser potensiometer untuk mengubah CO2 (kiri 400 ppm, kanan 3000 ppm).
- DHT22 paling kanan adalah sensor luar. Ubah kelembapannya untuk melihat saran di LCD dan pesan bot berubah. Kalau sensor luar gagal dibaca, sistem tetap jalan: data luar terakhir dipakai sampai 1 menit, setelah itu LCD menambah halaman "Sensor luar tidak terbaca" dan saran ditulis tanpa membandingkan udara luar.
- Untuk memicu prediksi, naikkan kelembapan pelan-pelan (misalnya 1% tiap beberapa detik) dari 60% ke 70%. Setelah tren bertahan 1 menit, LCD menambah halaman "Awas! BAHAYA dalam ~X menit".
- Klik tombol biru sebentar untuk langsung pindah halaman LCD. Tahan 5 detik untuk restart (LCD menghitung mundur, lepas sebelum 5 detik untuk batal).
- Isi pesan bot selalu muncul di Serial Monitor walau token belum diisi.

## Pilihan lain: jalankan Wokwi di Antigravity atau VS Code

Simulasinya sama dengan wokwi.com, tetapi kode di-compile di komputer sendiri, jadi tidak perlu antre compile seperti di wokwi.com. Simulator Wokwi versi gratis tetap butuh internet. Mode tanpa internet sama sekali hanya untuk lisensi berbayar.

Persiapan (sekali saja, contoh untuk Mac dengan Homebrew):

```bash
brew install arduino-cli
arduino-cli core install esp32:esp32 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install "DHT sensor library for ESPx" "LiquidCrystal I2C"
```

Paket ESP32 berukuran sekitar 300 MB. Kalau unduhan terputus, jalankan ulang perintah kedua.

Di Windows:

1. Pasang Git for Windows (sekaligus memasang Git Bash) dan arduino-cli. arduino-cli bisa dipasang dengan `winget install ArduinoSA.CLI` di PowerShell, lalu tutup dan buka lagi jendelanya.
2. Jalankan dua perintah `arduino-cli` di atas (tanpa `brew`).
3. Di Antigravity atau VS Code, pilih Git Bash sebagai terminal (tanda panah di sebelah tombol + pada panel Terminal), karena `compile.sh` dan `upload.sh` adalah skrip bash yang tidak jalan di PowerShell atau CMD.
4. Port ESP32 di Windows bernama `COM3`, `COM4`, dan seterusnya. `upload.sh` mencarinya sendiri; kalau tidak ketemu, lihat nomornya di Device Manager bagian Ports, lalu jalankan `./wokwi/upload.sh COM4`. Kalau ESP32 tidak muncul di sana, pasang driver CH340 atau CP210x sesuai chip USB di papan.

Lalu di Antigravity atau VS Code:

1. Pasang extension Wokwi Simulator dari menu Extensions.
2. Pilih File, Open Folder, lalu buka folder `wokwi` (bukan folder repo), supaya Wokwi langsung menemukan `wokwi.toml`.
3. Tekan F1, pilih `Wokwi: Request a New License`, klik Open. Di browser klik GET YOUR LICENSE, login ke akun Wokwi, lalu konfirmasi di browser dan di aplikasi. Langkah ini cukup sekali.
4. Buka Terminal, New Terminal, lalu jalankan `./compile.sh`. Ulangi setiap kali `sketch.ino` diubah.
5. Tekan F1, pilih `Wokwi: Start Simulator`. Rangkaian muncul di panel samping dan Serial Monitor di panel bawah. Cara demonya sama dengan di atas.

`compile.sh` menyalin `sketch.ino` ke `build/sketch/` sebelum di-compile, karena arduino-cli mewajibkan nama file `.ino` sama dengan nama foldernya. Hasil compile ada di `wokwi/build/` dan tidak ikut ke GitHub. `compile.sh` selalu memakai pengaturan simulasi, walaupun `pengaturan_alat.h` ada.

## Langkah 2: Sambungkan bot Telegram

1. Di Telegram, chat @BotFather, kirim `/newbot`, ikuti langkahnya, salin token.
2. Chat bot kamu sekali (kirim "halo"), supaya bot boleh mengirim pesan ke kamu.
3. Chat @userinfobot untuk melihat Chat ID kamu.
4. Untuk alat asli, isi token dan Chat ID di `wokwi/pengaturan_alat.h` (lihat bagian alat asli). Untuk coba di Wokwi, isi `BOT_TOKEN` dan `CHAT_ID` di bagian pengaturan simulasi `sketch.ino`, tetapi jangan di-commit.

Penting: jangan simpan proyek Wokwi yang berisi token di akun publik, dan jangan unggah token ke GitHub. Siapa pun yang punya token bisa mengendalikan bot kamu. Kalau terlanjur bocor, minta token baru di @BotFather dengan `/revoke`.

## Langkah 3: Buka diagram

Buka `drawio/rancangan_sistem.drawio` di draw.io. Ada 2 halaman di bagian bawah: Diagram Blok dan Flowchart. Untuk laporan, ekspor lewat File, Export as, PNG.

## Logika fuzzy

Input kelembapan (%): kering (0, 0, 35, 45), normal (35, 45, 50, 60), tinggi (50, 65, 80), sangat tinggi (70, 80, 100, 100).
Input CO2 (ppm): baik (400, 400, 700, 900), sedang (700, 1000, 1300), buruk (1000, 1400, 3000, 3000).
Output status (0 sampai 100): aman (0, 0, 25, 45), waspada (30, 50, 70), bahaya (55, 75, 100, 100).
Status akhir: di bawah 35 Aman, 35 sampai 64 Waspada, 65 ke atas Bahaya.

| Kelembapan \ CO2 | Baik | Sedang | Buruk |
|---|---|---|---|
| Kering | Waspada | Waspada | Bahaya |
| Normal | Aman | Aman | Waspada |
| Tinggi | Waspada | Waspada | Bahaya |
| Sangat tinggi | Bahaya | Bahaya | Bahaya |

Metode: Mamdani, AND memakai min, agregasi memakai max, defuzzifikasi centroid (dihitung tiap 0,5 dengan aturan trapesium, selisihnya dengan scikit-fuzzy paling besar 0,01).

Dengan CO2 600 ppm, status Aman ada di kelembapan 39,1 sampai 56,6%, dan Bahaya mulai dari 73,4%. Kelompok kering membuat kelembapan di bawah sekitar 39% dinilai Waspada, sesuai batas bawah 40% yang dipakai di laporan.

Nilai sensor di luar rentang (kelembapan di bawah 0 atau di atas 100, CO2 di bawah 400 atau di atas 3000 ppm) dibatasi dulu ke rentang di atas. Sensor MH-Z19B bisa membaca sampai 5000 ppm, dan tanpa pembatasan ini penyebab status tidak terbaca.

Histeresis: status naik langsung, tetapi baru turun kalau nilai sudah 3 poin di bawah batas (di bawah 32 untuk kembali Aman, di bawah 62 untuk turun dari Bahaya). Tanpa ini, nilai sensor yang bergoyang sedikit di sekitar batas membuat status bolak-balik dan bot mengirim pesan terus. Pada uji derau acak selama 1 jam, jumlah pesan turun dari 861 menjadi 1.

Penyebab dan saran di pesan bot diambil dari aturan fuzzy yang membuat status Waspada atau Bahaya (udara kering, kelembapan tinggi, dan/atau CO2 buruk), jadi selalu sejalan dengan status.

Batas-batas angka di atas adalah rancangan awal. Untuk laporan, cari rujukan resmi soal kelembapan ideal ruang perangkat elektronik dan batas CO2 dalam ruang, lalu sesuaikan kalau perlu.

## Tampilan LCD

LCD memakai bahasa sehari-hari dan berganti halaman tiap 3 detik:

| Halaman | Contoh | Kapan muncul |
|---|---|---|
| Status | `Udara: WASPADA` / `Terlalu kering` | Selalu. Penyebab: terlalu lembap, terlalu kering, udara pengap (CO2 tinggi), atau gabungannya |
| Angka | `Kelembapan:  30%` / `CO2: 600 ppm` | Selalu |
| Saran | `Buka pintu dan` / `naikkan suhu AC` | Saat Waspada atau Bahaya. Isinya sama dengan saran di pesan bot |
| Prediksi | `Awas! BAHAYA` / `dalam ~12 menit` | Saat tren memprediksi Bahaya |
| Sensor luar | `Sensor luar` / `tidak terbaca` | Saat sensor luar gagal dibaca |

Saat status berubah, LCD langsung kembali ke halaman status. Lampu latar LCD tetap menyala.

Tombol (GPIO32 ke GND):
- Tekan sebentar: langsung pindah ke halaman berikutnya.
- Tahan: LCD menghitung mundur "Restart dalam 4, 3, ...". Setelah 5 detik ESP32 restart, dan pesan MENYALA di bot menyebut "restart lewat tombol". Lepas sebelum 5 detik untuk batal.
- Saat bot sedang mengirim pesan (beberapa detik), tombol baru terbaca setelah pengiriman selesai.

## Pesan yang dikirim bot

- Sistem menyala, beserta penyebabnya (listrik baru dinyalakan, watchdog, tegangan turun, dan lain-lain).
- Status berubah (Waspada, Bahaya, atau Pulih ke Aman).
- Pengingat tiap 10 menit selama masih Bahaya.
- Peringatan dini kalau tren memprediksi Bahaya dalam 30 menit ke depan (paling sering tiap 10 menit). Laju perubahan kelembapan dan CO2 dihitung dengan regresi linear dari data 1 menit terakhir, lalu fuzzy dihitung untuk menit ke-1 sampai ke-30 dengan nilai perkiraan itu. Menit pertama yang hasilnya Bahaya dilaporkan. Prediksi baru dipakai setelah bertahan 1 menit, karena di awal tren data 1 menit terakhir masih bercampur data sebelum tren dan perkiraannya terlalu lama.
- Sensor gagal: kelembapan dalam atau CO2 tidak terbaca selama 1 menit, lalu pesan pulih saat sensor terbaca lagi.

Pesan penting yang gagal terkirim karena jaringan dicoba ulang setelah 30 detik, lalu jedanya dilipatgandakan sampai paling lama 5 menit. Pesan yang akhirnya terkirim diberi catatan berapa menit tertunda.

## Alat asli

### Komponen

| Komponen | Jumlah | Catatan |
|---|---|---|
| ESP32 DevKit dengan modul ESP32-WROOM-32 (30 atau 38 pin), disarankan port USB Type-C | 1 | Hindari modul WROVER, karena GPIO16 dan GPIO17 di modul itu dipakai memori tambahan (PSRAM) sehingga MH-Z19B tidak bisa disambung ke sana. Wokwi hanya punya versi Micro-USB, tetapi jenis port tidak memengaruhi rangkaian maupun program. Di papan 30 pin urutan pin berbeda dengan gambar Wokwi, jadi sambungkan menurut tulisan nomor GPIO, dan pin 5V biasanya bertulisan VIN |
| DHT22 | 2 | Dalam ruang dan koridor. Modul DHT22 dengan papan kecil biasanya sudah punya resistor pull-up. Sensor tanpa papan butuh resistor pull-up sekitar 4,7 kilo-ohm dari pin data ke 3,3V |
| Sensor CO2 MH-Z19B | 1 | VIN ke 5V, GND ke GND, TX sensor ke GPIO16, RX sensor ke GPIO17. Jalur data sensor bekerja di 3,3V, jadi aman langsung ke ESP32 |
| LCD 16x2 + modul I2C | 1 | Alamat I2C (0x27 atau 0x3F) dicari otomatis. Modul I2C yang diberi 5V biasanya menarik jalur SDA/SCL ke 5V, padahal pin ESP32 bekerja di 3,3V. Pakai pengubah level (level shifter) atau pastikan pull-up modul ke 3,3V |
| LED hijau, kuning, merah + resistor 220 ohm | 3 | |
| Tombol tekan (push button) | 1 | Satu kaki ke GPIO32, kaki seberangnya ke GND. Tidak perlu resistor, kode memakai pull-up bawaan ESP32 |
| Buzzer pasif | 1 | Kode memakai `tone()` untuk bunyi 1000 Hz |
| Adaptor 5V minimal 1A (lebih aman 2A) dan kabel USB data | 1 | ESP32 saat memakai WiFi dan MH-Z19B saat mengukur butuh arus cukup besar. Adaptor lemah membuat ESP32 restart, dan pesan MENYALA akan menyebut "tegangan listrik turun" |
| Breadboard dan kabel jumper | | Untuk uji coba saja. Sambungan breadboard lama-lama kendor, membuat sensor sering gagal baca atau ESP32 restart |
| PCB lubang (PCB dot matrix), header female, terminal sekrup | | Untuk pemasangan permanen. ESP32 ditancapkan ke header female supaya mudah diganti, jalur 3,3V, 5V, dan GND disolder di PCB, kabel sensor luar dan MH-Z19B lewat terminal sekrup. Tanpa solder: pakai papan terminal (terminal shield) untuk ESP32. PCB tidak ada di Wokwi karena Wokwi hanya mensimulasikan sambungan listrik |
| Kotak (box project) berlubang ventilasi | 1 | DHT22 dalam dan MH-Z19B diletakkan di dekat lubang atau di luar kotak supaya yang diukur udara ruangan |

Sambungan pin: DHT22 dalam GPIO15, DHT22 luar GPIO19, MH-Z19B GPIO16 (RX ESP32) dan GPIO17 (TX ESP32), LED hijau 25, kuning 26, merah 27, buzzer 13, tombol 32, LCD SDA 21 dan SCL 22. Semua GND disatukan. Potensiometer di GPIO34 hanya untuk Wokwi.

Kabel DHT22 luar: kabel panjang membuat sinyal melemah. Pakai kabel sependek mungkin. Kalau perlu kabel panjang, DHT22 boleh diberi daya 5V asalkan resistor pull-up pin data tetap ke 3,3V (bukan ke 5V), supaya pin ESP32 tidak kemasukan 5V. Uji dulu dengan panjang kabel yang akan dipasang: Serial Monitor tidak boleh sering menulis "Sensor luar gagal dibaca".

Menurut datasheet, MH-Z19B mengkalibrasi diri otomatis dengan menganggap nilai terendah dalam 24 jam sama dengan udara luar (sekitar 400 ppm). Jadi lab perlu mendapat udara segar (misalnya pintu dibuka) setidaknya sekali sehari. Kalau tidak, angka CO2 bisa pelan-pelan terbaca lebih rendah dari sebenarnya.

### Upload ke ESP32

1. Siapkan arduino-cli seperti di bagian Antigravity/VS Code di atas.
2. Salin `wokwi/pengaturan_alat.contoh.h` menjadi `wokwi/pengaturan_alat.h`, lalu isi nama WiFi, sandi WiFi, token bot, dan Chat ID. File ini tidak ikut ke GitHub.
3. Colokkan ESP32 dengan kabel USB data. Kalau port tidak muncul, pasang driver sesuai chip USB di papan (CP210x atau CH340).
4. Jalankan `./wokwi/upload.sh`. Skrip menolak upload kalau `pengaturan_alat.h` belum ada, nama WiFi belum diisi, atau `PAKAI_MHZ19` bukan 1.
5. Lihat Serial Monitor dengan perintah yang ditampilkan di akhir upload.

Yang seharusnya terlihat setelah alat menyala:
1. Serial Monitor menulis alamat LCD yang ditemukan, lalu "WiFi terhubung".
2. Bot mengirim pesan MENYALA.
3. LCD menampilkan "Pemanasan CO2" dengan hitungan mundur 3 menit. Selama itu semua LED mati.
4. Setelah 3 menit, LCD bergantian menampilkan status, angka, dan saran, dan salah satu LED menyala.

Pengaman di alat asli:
- Tombol restart: tahan tombol 5 detik kalau alat perlu dinyalakan ulang tanpa mencabut adaptor.
- Watchdog: kalau program macet lebih dari 1 menit, ESP32 restart sendiri dan bot mengirim pesan MENYALA dengan penyebab "watchdog".
- WiFi yang putus lebih dari 30 detik disambung ulang.
- Batas waktu kirim pesan dipasang (sambungan 5 detik, jabat tangan TLS 10 detik, jawaban 5 detik). Batas bawaan jabat tangan TLS di ESP32 adalah 120 detik, sehingga program bisa berhenti 2 menit saat internet putus-putus.
- Sensor yang gagal sesekali diabaikan. Baru setelah 3 kali gagal berturut-turut LCD menulis "Sensor gagal" dan semua LED serta buzzer mati, dan setelah 1 menit bot diberi tahu.

## Keterbatasan

- Belum diuji di hardware asli. Logika program diuji dengan simulasi di komputer (sensor, WiFi, dan Telegram tiruan) dan di Wokwi. Bagian yang hanya bisa dibuktikan di alat asli: kabel DHT22 panjang, level tegangan LCD, pembacaan MH-Z19B, dan batas waktu kirim pesan di jaringan sungguhan.
- Sensor DHT22 luar awalnya di GPIO4 dan di Wokwi selalu gagal dibaca (TIMEOUT). Setelah dipindah ke GPIO19, sensor terbaca normal di Wokwi. Kenapa GPIO4 gagal belum diketahui.
- Selama 3 menit pertama setelah menyala (pemanasan MH-Z19B), status ruangan belum dinilai, termasuk kelembapan.
- Prediksi memakai garis lurus dari data 1 menit terakhir, jadi bisa meleset kalau perubahan tidak rata (misalnya pintu dibuka sebentar). Peringatan dini juga baru keluar 1 menit setelah tren dimulai.
- Selama mengirim pesan bot program berhenti membaca sensor. Biasanya hanya beberapa detik, dan batas waktu di atas membatasinya sekitar 20 detik per pesan. Perhitungan tren memakai waktu baca sebenarnya, jadi hasilnya tidak ikut melenceng.
- Kalibrasi otomatis MH-Z19B butuh udara segar setidaknya sekali sehari (lihat bagian alat asli).
