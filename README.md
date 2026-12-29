# labguard-fuzzy-iot

Sistem Peringatan Dini Kelembapan dan Suhu Lab Komputer

Sistem membaca kelembapan dan suhu di lab komputer, menilai kondisi ruangan dengan fuzzy logic (Aman, Waspada, Bahaya), memprediksi kapan ruangan masuk zona bahaya, lalu mengirim peringatan lewat bot Telegram. Sensor di luar ruangan dipakai untuk membandingkan kelembapan, supaya saran yang dikirim tepat (buka pintu atau justru tahan pintu tertutup).

![Diagram blok sistem](drawio/diagram_blok.png)

## Gambaran prototipe

Rangkaian prototipe di Wokwi. Gambar ini dibuat otomatis dari `wokwi/diagram.json` (bukan tangkapan layar), jadi letak komponen dan jalur kabelnya sama dengan di Wokwi. Warna kabel di Wokwi: hitam GND, merah 3,3V, oranye 5V. Di alat asli ada tiga tambahan yang tidak ada di Wokwi: LCD disambung lewat level shifter (pengubah tegangan 3,3V ke 5V), buzzer disambung lewat resistor 220 ohm, dan kabel data DHT22 luar juga lewat resistor 220 ohm. Kedua resistor itu pengaman supaya pin ESP32 tidak kelebihan arus atau kemasukan listrik statis dari kabel panjang.

![Rangkaian prototipe dari Wokwi](gambar/rangkaian_wokwi.png)

Perkiraan bentuk alat jadi: kotak ABS X7, 215 x 145 x 85 mm. LCD, 3 LED, tombol, dan lubang buzzer ada di tutup depan. Di sisi kiri ada lubang USB, lubang reset, kabel sensor luar, dan ventilasi. DHT22 dalam menempel di luar dinding kanan bagian bawah, jauh dari udara hangat ESP32. Gambar ini perkiraan, bukan foto alat.

![Perkiraan tampilan alat jadi](gambar/casing_tampilan.png)

![Ukuran kotak dan letak lubang](gambar/casing_ukuran.png)

Sensor DHT22 luar dipasang di dinding koridor, tinggi sekitar 1,5 m, di dalam kotak kecil putih sekitar 80 x 80 x 60 mm. Bagian atas kotak tertutup supaya hujan tidak masuk, dan lubangnya hanya di bagian bawah supaya udara koridor tetap mengalir. Sensor juga harus terlindung dari sinar matahari, karena suhu luar dipakai untuk menghitung kelembapan absolut.

![Pelindung DHT22 luar](gambar/pelindung_sensor_luar.png)

Kabel sensor luar keluar dari sisi kiri kotak alat, menyusur dinding, lalu lewat sela atas pintu di pojok dekat engsel (bagian yang paling sedikit bergerak) dengan kabel telepon pipih. Kalau sela pintunya terlalu rapat, kabel dilewatkan lewat lubang kecil di dinding triplek sebagai cadangan.

![Jalur kabel sensor luar](gambar/jalur_kabel_luar.png)

## Isi folder

| File | Dibuka di | Fungsi |
|---|---|---|
| `wokwi/sketch.ino` | Wokwi | Kode ESP32 (dipakai untuk simulasi dan alat asli) |
| `wokwi/diagram.json` | Wokwi | Rangkaian komponen |
| `wokwi/libraries.txt` | Wokwi | Daftar library |
| `wokwi/compile.sh`, `wokwi/wokwi.toml` | Antigravity / VS Code | Compile dan jalankan simulasi Wokwi dari aplikasi di komputer |
| `wokwi/pengaturan_alat.contoh.h` | Editor teks | Contoh pengaturan untuk alat asli (WiFi dan token bot) |
| `wokwi/upload.sh` | Terminal | Compile dan upload ke ESP32 asli |
| `drawio/rancangan_sistem.drawio` | draw.io | Diagram blok dan flowchart (2 halaman) |
| `drawio/diagram_blok.png` | | Gambar diagram blok (ekspor dari file draw.io) |
| `python/fuzzy_kelas.py` | Terminal / VS Code | Uji fuzzy, grafik untuk laporan |
| `python/output/` | | Grafik fungsi keanggotaan, permukaan fuzzy, tabel uji |
| `tools/cek_fuzzy.py` | Terminal | Memastikan fuzzy di ESP32 sama dengan versi Python |
| `tools/gambar_rangkaian.py` | Terminal | Membuat ulang `gambar/rangkaian_wokwi.png` dari `wokwi/diagram.json` |
| `web/` | Browser HP | Web pemantau (Next.js di Vercel), dibuka lewat QR di bawah LCD. Lihat `web/README.md` |
| `gambar/` | | Gambar rangkaian prototipe, perkiraan bentuk kotak alat, pelindung sensor luar, dan jalur kabelnya |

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
Letak komponen di rangkaian: tombol, LED, dan buzzer di kiri ESP32; LCD di kanan atas; DHT22 dalam di bawah kanan ESP32, dan DHT22 luar sengaja dipisah lebih jauh di pojok kanan bawah karena nanti dipasang di luar ruangan. Tiap komponen diletakkan di sisi pin yang dipakainya, jadi kabelnya tidak menyeberangi papan ESP32. Kabel hitam GND, merah 3,3V, oranye 5V. LED dan DHT22 sengaja dipasang terbalik (kaki di atas) supaya kabelnya pendek.

- Klik DHT22 kanan bawah yang lebih dekat ke ESP32 (dalam ruang) untuk mengatur kelembapan dan suhu. Contoh: kelembapan 80% (Bahaya), kelembapan 30% (udara terlalu kering, Waspada), suhu 31 C (terlalu panas, Waspada), atau kelembapan 70% dengan suhu 31 C (panas dan lembap, Bahaya).
- DHT22 paling kanan adalah sensor luar. Ubah kelembapannya untuk melihat saran di LCD dan pesan bot berubah. Kalau sensor luar gagal dibaca, sistem tetap jalan: data luar terakhir dipakai sampai 1 menit, setelah itu LCD menambah halaman "Sensor luar tidak terbaca" dan saran ditulis tanpa membandingkan udara luar.
- Untuk memicu prediksi, naikkan kelembapan pelan-pelan (misalnya 1% tiap beberapa detik) dari 60% ke 70%, atau dengan kelembapan 62% naikkan suhu bertahap dari 25 C ke 27 C (misalnya 0,5 C tiap beberapa detik), lalu biarkan. Jangan sampai 28 C, karena di situ status sudah langsung Bahaya. Sekitar 1 menit setelah mulai, LCD menambah halaman "Awas! BAHAYA dalam ~X menit". Kalau nilainya dilompatkan sekaligus, tidak ada tren yang bisa dihitung dan prediksi tidak muncul.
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
4. Untuk alat asli, isi token dan Chat ID di `wokwi/pengaturan_alat.h` (lihat bagian alat asli). File itu punya 3 slot penerima (`CHAT_ZACKY`, `CHAT_DOSEN`, `CHAT_GRUP`); pilih satu dengan `PAKAI_CHAT 1`, `2`, atau `3`. Untuk beberapa penerima sekaligus, buat grup Telegram berisi bot dan orang-orangnya, lalu pakai ID grup (diawali tanda minus). Orang yang dikirimi pesan harus pernah menekan Start di bot. Untuk coba di Wokwi, isi `BOT_TOKEN` dan `CHAT_ID` di bagian pengaturan simulasi `sketch.ino`, tetapi jangan di-commit.

Penting: jangan simpan proyek Wokwi yang berisi token di akun publik, dan jangan unggah token ke GitHub. Siapa pun yang punya token bisa mengendalikan bot kamu. Kalau terlanjur bocor, minta token baru di @BotFather dengan `/revoke`.

## Langkah 3: Buka diagram

Buka `drawio/rancangan_sistem.drawio` di draw.io. Ada 2 halaman di bagian bawah: Diagram Blok dan Flowchart. Untuk laporan, ekspor lewat File, Export as, PNG.

## Logika fuzzy

Input kelembapan (%): kering (0, 0, 35, 45), normal (35, 45, 50, 60), tinggi (50, 65, 80), sangat tinggi (70, 80, 100, 100).
Input suhu (C): dingin (10, 10, 20, 23), nyaman (20, 23, 26, 29), panas (26, 29, 40, 40).
Output status (0 sampai 100): aman (0, 0, 25, 45), waspada (30, 50, 70), bahaya (55, 75, 100, 100).
Status akhir: di bawah 35 Aman, 35 sampai 64 Waspada, 65 ke atas Bahaya.

| Kelembapan \ Suhu | Dingin | Nyaman | Panas |
|---|---|---|---|
| Kering | Waspada | Waspada | Bahaya |
| Normal | Waspada | Aman | Waspada |
| Tinggi | Waspada | Waspada | Bahaya |
| Sangat tinggi | Bahaya | Bahaya | Bahaya |

Metode: Mamdani, AND memakai min, agregasi memakai max, defuzzifikasi centroid (dihitung tiap 0,5 dengan aturan trapesium, selisihnya dengan scikit-fuzzy paling besar 0,01).

Batas nyaman mengikuti Permenkes 48/2016 tentang Standar K3 Perkantoran: suhu 23 sampai 26 C dan kelembapan 40 sampai 60%. Dengan suhu 25 C, status Aman ada di kelembapan 39,1 sampai 56,6%, dan Bahaya mulai dari 73,4%. Dengan kelembapan 50%, status Aman ada di suhu 21,2 sampai 27,8 C. Ruangan panas menjadi Bahaya kalau udaranya juga terlalu lembap atau terlalu kering: pada suhu 29 C ke atas, Bahaya di kelembapan di bawah 41% atau di atas 55,4%.

Nilai sensor di luar rentang (kelembapan di bawah 0 atau di atas 100, suhu di bawah 10 atau di atas 40 C) dibatasi dulu ke rentang di atas. DHT22 bisa membaca -40 sampai 80 C, dan tanpa pembatasan ini penyebab status tidak terbaca.

Histeresis: status naik langsung, tetapi baru turun kalau nilai sudah 3 poin di bawah batas (di bawah 32 untuk kembali Aman, di bawah 62 untuk turun dari Bahaya). Tanpa ini, nilai sensor yang bergoyang sedikit di sekitar batas membuat status bolak-balik dan bot mengirim pesan terus. Pada uji derau acak selama 1 jam, jumlah pesan turun dari 922 menjadi 1.

Penyebab dan saran di pesan bot diambil dari aturan fuzzy yang membuat status Waspada atau Bahaya (udara kering atau lembap, dan/atau suhu dingin atau panas), jadi selalu sejalan dengan status.

Saran untuk masalah suhu selalu lewat AC dengan pintu tertutup. Perbandingan dengan udara luar hanya dipakai kalau masalahnya kelembapan saja, memakai kelembapan absolut (gram uap air per m3). Pintu disarankan dibuka hanya kalau udara luar jelas lebih membantu (selisih lebih dari 1 g/m3); kalau selisihnya kecil, pintu tetap ditutup.

## Tampilan LCD

LCD memakai bahasa sehari-hari dan berganti halaman tiap 10 detik:

| Halaman | Contoh | Kapan muncul |
|---|---|---|
| Status | `Udara: WASPADA` / `Terlalu kering` | Selalu. Penyebab: terlalu lembap, terlalu kering, terlalu panas, terlalu dingin, atau gabungannya (misalnya `Panas & lembap`) |
| Angka | `Kelembapan:  30%` / `Suhu:   25.0 C` | Selalu |
| Dalam dan luar | `Dalam  46% 24.5C` / `Luar   57% 27.4C` | Selalu. Kalau sensor luar gagal, baris kedua `Luar    --` |
| Arti status | `AMAN jika:` / teks berjalan `suhu 23-26 C dan kelembapan 40-60%`, lalu `WASPADA jika:` / `di luar batas aman, tapi belum bahaya`, lalu `BAHAYA jika:` / `kelembapan >73%, atau suhu >27 C saat udara kering/lembap` | Selalu, tiga halaman. AMAN memakai batas Permenkes 48/2016; batas BAHAYA dihitung dari aturan fuzzy. Tiap halaman tampil sampai teksnya berjalan satu putaran (11 sampai 18 detik) |
| Saran | `Buka pintu dan` / `naikkan suhu AC` | Saat Waspada atau Bahaya. Isinya sama dengan saran di pesan bot |
| Prediksi | `Awas! BAHAYA` / `dalam ~12 menit` | Saat tren memprediksi Bahaya |
| Sensor luar | `Sensor luar` / `tidak terbaca` | Saat sensor luar gagal dibaca |

Saat status berubah, LCD langsung kembali ke halaman status. Lampu latar LCD tetap menyala.

Setelah alat menyala atau restart, LCD menampilkan loading dengan bar persen: `Memulai alat`, `Sambung WiFi` (sampai 50%), `Kirim pesan bot` (sampai 70%), lalu `Membaca sensor` (sampai 100%). Bacaan DHT22 pertama dibuang, karena DHT22 mengirim hasil pengukuran sebelumnya sehingga bacaan pertama setelah menyala bisa basi. Setelah itu angka di LCD naik dari 0 sampai nilai sebenarnya dalam sekitar 2 detik, baru halaman status tampil. Selama loading dan saat restart lewat tombol, semua LED mati; LED baru menyala setelah angka tampil.

Tombol (GPIO32 ke GND):
- Tekan sebentar: langsung pindah ke halaman berikutnya.
- Tahan: LCD menghitung mundur "Restart dalam 4, 3, ...". Setelah 5 detik ESP32 restart, dan pesan MENYALA di bot menyebut "restart lewat tombol". Lepas sebelum 5 detik untuk batal.
- Saat bot sedang mengirim pesan (beberapa detik), tombol baru terbaca setelah pengiriman selesai.

## Pesan yang dikirim bot

- Sistem menyala, beserta penyebabnya (listrik baru dinyalakan, watchdog, tegangan turun, dan lain-lain).
- Status berubah (Waspada, Bahaya, atau Pulih ke Aman). Bahaya langsung dikirim. Waspada dan Pulih baru dikirim kalau statusnya bertahan 2 menit, supaya kelembapan yang meloncat sebentar di sekitar batas (misalnya saat pintu dibuka) tidak mengirim Waspada dan Pulih bergantian. LED dan LCD tetap langsung berubah.
- Pengingat tiap 10 menit selama masih Bahaya.
- Peringatan dini kalau tren memprediksi Bahaya dalam 30 menit ke depan (paling sering tiap 10 menit). Laju perubahan kelembapan dan suhu dihitung dengan regresi linear dari data 1 menit terakhir, lalu fuzzy dihitung untuk menit ke-1 sampai ke-30 dengan nilai perkiraan itu. Menit pertama yang hasilnya Bahaya dilaporkan. Prediksi baru dipakai setelah bertahan 1 menit, karena di awal tren data 1 menit terakhir masih bercampur data sebelum tren dan perkiraannya terlalu lama.
- Sensor gagal: DHT22 dalam tidak terbaca selama 1 menit, lalu pesan pulih saat sensor terbaca lagi.

Bagian pesan dipisah baris kosong (status, angka dalam dan luar, penyebab, saran) supaya mudah dibaca di HP. Nilai fuzzy tidak ditulis di pesan bot, hanya label statusnya. Nilainya tetap tampil di Serial Monitor.

### Perintah bot

Bot juga menjawab perintah. Daftarnya muncul di tombol menu "/" Telegram (dipasang otomatis saat alat menyala), atau bisa diketik sendiri:

| Perintah | Isi jawaban |
|---|---|
| `/status` | Kondisi lengkap: status, angka dalam dan luar, penyebab, saran |
| `/suhu` | Suhu dalam dan luar, status di bawahnya |
| `/kelembapan` | Kelembapan dalam dan luar, status di bawahnya |
| `/saran` | Status, penyebab, dan saran |
| `/prediksi` | Perkiraan menit menuju Bahaya dan arah tren 1 menit terakhir |
| `/alat` | Lama menyala, sinyal WiFi, sensor dalam dan luar terbaca atau tidak, pesan tertunda, jumlah restart, gagal kirim, kirim web paling lama |
| `/bantuan` | Daftar perintah |

Hanya chat dengan `CHAT_ID` yang dijawab, chat dari orang lain diabaikan. Perintah yang dikirim saat alat mati tidak dijawab setelah alat menyala, supaya tidak ada jawaban basi. Perintah ditangani tugas terpisah di core 0 dengan long polling (menunggu pesan baru sampai 25 detik), jadi pembacaan sensor dan LCD tidak ikut tertahan.

Pesan penting yang gagal terkirim karena jaringan dicoba ulang setelah 30 detik, lalu jedanya dilipatgandakan sampai paling lama 5 menit. Pesan yang akhirnya terkirim diberi catatan berapa menit tertunda.

## Web pemantau

Kondisi lab bisa dilihat siapa saja di HP lewat **https://labguard-dun.vercel.app**. QR alamat ini ditempel di bawah LCD. Halaman depan berisi kotak Lab 401 sampai 405; baru Lab 404 yang memakai alat, lainnya "Segera hadir". Halaman Lab 404 menampilkan status, angka dalam dan luar, saran, prediksi, dan grafik 24 jam, dan memperbarui sendiri. Kalau alat lebih dari 3 menit tidak mengirim data, halaman menulisnya dengan jelas supaya angka lama tidak dikira keadaan sekarang.

Alat mengirim data tiap 1 menit (isi `WEB_URL` dan `WEB_KUNCI` di `pengaturan_alat.h`; kosong = tidak dikirim). Peringatan Telegram tetap hanya untuk dosen pemegang lab. Cara memasang di Vercel ada di `web/README.md`.

## Alat asli

### Komponen

| Komponen | Jumlah | Catatan |
|---|---|---|
| ESP32 DevKit dengan modul ESP32-WROOM-32 (30 atau 38 pin), disarankan port USB Type-C | 1 | Wokwi hanya punya versi Micro-USB, tetapi jenis port tidak memengaruhi rangkaian maupun program. Di papan 30 pin urutan pin berbeda dengan gambar Wokwi, jadi sambungkan menurut tulisan nomor GPIO, dan pin 5V biasanya bertulisan VIN |
| DHT22 | 2 | Dalam ruang (kelembapan dan suhu untuk fuzzy) dan koridor (untuk saran). Modul DHT22 dengan papan kecil biasanya sudah punya resistor pull-up. Sensor tanpa papan butuh resistor pull-up sekitar 4,7 kilo-ohm dari pin data ke 3,3V |
| LCD 16x2 + modul I2C | 1 | Alamat I2C (0x27 atau 0x3F) dicari otomatis. Modul I2C yang diberi 5V biasanya menarik jalur SDA/SCL ke 5V, padahal pin ESP32 bekerja di 3,3V. Pakai pengubah level (level shifter) atau pastikan pull-up modul ke 3,3V |
| LED hijau, kuning, merah + resistor 220 ohm | 3 | |
| Tombol tekan (push button) | 1 | Satu kaki ke GPIO32, kaki seberangnya ke GND. Tidak perlu resistor, kode memakai pull-up bawaan ESP32 |
| Buzzer pasif | 1 | Penanda gangguan alat lewat jumlah bip, bukan alarm BAHAYA. Kode memakai `tone()` untuk bunyi 1000 Hz. Pasang lewat resistor 220 ohm: buzzer pasif jenis kumparan (sekitar 16 ohm) menarik arus melebihi batas pin ESP32 kalau disambung langsung |
| Adaptor 5V minimal 1A (lebih aman 2A) dan kabel USB data | 1 | ESP32 saat memakai WiFi butuh arus cukup besar. Adaptor lemah membuat ESP32 restart, dan pesan MENYALA akan menyebut "tegangan listrik turun" |
| Breadboard dan kabel jumper | | Untuk uji coba saja. Sambungan breadboard lama-lama kendor, membuat sensor sering gagal baca atau ESP32 restart |
| PCB lubang (PCB dot matrix), header female, terminal sekrup | | Untuk pemasangan permanen. ESP32 ditancapkan ke papan terminal (terminal shield) atau ke header female yang disolder di PCB, supaya mudah diganti. Jalur 3,3V, 5V, dan GND disolder di PCB, kabel sensor luar lewat terminal sekrup. PCB tidak ada di Wokwi karena Wokwi hanya mensimulasikan sambungan listrik |
| Kotak (box project) berlubang ventilasi | 1 | DHT22 dalam dipasang di luar dinding kotak, jauh dari ESP32 dan LCD yang hangat, supaya yang diukur udara ruangan |

Sambungan pin: DHT22 dalam GPIO15, DHT22 luar GPIO19, LED hijau 25, kuning 26, merah 27, buzzer 13, tombol 32, LCD SDA 21 dan SCL 22. Semua GND disatukan.

Kabel DHT22 luar: kabel panjang membuat sinyal melemah. Pakai kabel sependek mungkin. Modul DHT22 berpapan kecil diberi daya 3,3V, **jangan 5V**: resistor pull-up di papannya tersambung ke kaki +, jadi kalau + diberi 5V, kaki data ikut 5V dan masuk ke pin ESP32 yang hanya tahan 3,3V. Pasang resistor 220 ohm di kabel data, di ujung dekat ESP32. Uji dulu dengan panjang kabel yang akan dipasang: Serial Monitor tidak boleh sering menulis "Sensor luar gagal dibaca".

Suhu DHT22 dalam ikut naik kalau sensor menempel pada kotak yang hangat (ESP32 dan regulator di dalamnya). Pasang sensor di luar dinding kotak, jangan di depan hembusan AC, dan jangan terkena sinar matahari langsung. Bandingkan dengan termometer biasa saat alat pertama dipasang.

### Upload ke ESP32

1. Siapkan arduino-cli seperti di bagian Antigravity/VS Code di atas.
2. Salin `wokwi/pengaturan_alat.contoh.h` menjadi `wokwi/pengaturan_alat.h`, lalu isi nama WiFi, sandi WiFi, token bot, dan Chat ID. File ini tidak ikut ke GitHub.
3. Colokkan ESP32 dengan kabel USB data. Kalau port tidak muncul, pasang driver sesuai chip USB di papan (CP210x atau CH340).
4. Jalankan `./wokwi/upload.sh`. Skrip menolak upload kalau `pengaturan_alat.h` belum ada atau nama WiFi belum diisi.
5. Lihat Serial Monitor dengan perintah yang ditampilkan di akhir upload.

Yang seharusnya terlihat setelah alat menyala:
1. Serial Monitor menulis alamat LCD yang ditemukan, lalu "WiFi terhubung".
2. Bot mengirim pesan MENYALA.
3. Beberapa detik kemudian LCD bergantian menampilkan status, angka, dan saran, dan salah satu LED menyala.

Pengaman di alat asli:
- Tombol restart: tahan tombol 5 detik kalau alat perlu dinyalakan ulang tanpa mencabut adaptor.
- Watchdog: kalau program macet lebih dari 1 menit, ESP32 restart sendiri dan bot mengirim pesan MENYALA dengan penyebab "watchdog".
- Jejak restart: bagian program yang sedang jalan (program utama, perintah bot, kirim web) dicatat di memori RTC yang tidak terhapus saat restart. Setelah restart karena watchdog atau error, pesan MENYALA menyebut tugas yang tidak merespons (dicatat watchdog sesaat sebelum restart), tahap terakhir tiap bagian beserta lamanya, dan jumlah restart sejak listrik menyala. Jumlah restart, gagal kirim web dan bot, dan kirim web paling lama juga tampil di `/alat` dan ikut dikirim ke web (tidak tampil di halaman, bisa dilihat di `/api/terkini`).
- WiFi yang putus lebih dari 30 detik disambung ulang.
- Sertifikat HTTPS server (Telegram dan web) diperiksa dengan daftar CA bawaan ESP32, jadi alat menolak server palsu dan token bot serta kunci web tidak terkirim ke penyadap.
- Batas waktu kirim pesan dipasang (sambungan 5 detik, jabat tangan TLS 10 detik, jawaban 5 detik). Batas bawaan jabat tangan TLS di ESP32 adalah 120 detik, sehingga program bisa berhenti 2 menit saat internet putus-putus.
- Sensor yang gagal sesekali diabaikan. Baru setelah 3 kali gagal berturut-turut LCD menulis "Sensor gagal", semua LED mati, dan buzzer memberi 2 bip, dan setelah 1 menit bot diberi tahu.
- Buzzer hanya berbunyi saat alatnya bermasalah: 2 bip berarti DHT22 dalam tidak terbaca, 3 bip berarti WiFi putus lebih dari 10 detik, 4 bip berarti pesan Telegram gagal terkirim dan sedang dicoba ulang. Bip diulang tiap 5 detik sampai gangguannya selesai. Kalau ada beberapa gangguan sekaligus, yang dibunyikan jumlah bip paling kecil. Status BAHAYA tidak membunyikan buzzer, tandanya LED merah, LCD, dan pesan bot.

## Keterbatasan

- Sudah dirakit dan diuji di alat asli (LCD, kedua DHT22, LED, tombol, bot, web). Yang belum: uji lama di lab sungguhan, perbandingan suhu dengan termometer, dan batas waktu kirim saat internet benar-benar putus-putus.
- Sensor DHT22 luar awalnya di GPIO4 dan di Wokwi selalu gagal dibaca (TIMEOUT). Setelah dipindah ke GPIO19, sensor terbaca normal di Wokwi. Kenapa GPIO4 gagal belum diketahui.
- Prediksi memakai garis lurus dari data 1 menit terakhir, jadi bisa meleset kalau perubahan tidak rata (misalnya pintu dibuka sebentar). Peringatan dini juga baru keluar 1 menit setelah tren dimulai.
- Selama mengirim pesan bot program berhenti membaca sensor. Biasanya hanya beberapa detik, dan batas waktu di atas membatasinya sekitar 20 detik per pesan. Perhitungan tren memakai waktu baca sebenarnya, jadi hasilnya tidak ikut melenceng.
- Kadar CO2 (udara pengap karena banyak orang) tidak diukur. Sensor CO2 diganti suhu karena harganya mahal (sekitar Rp480 ribu).
