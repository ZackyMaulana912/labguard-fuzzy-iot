#!/bin/bash
# Compile dan upload ke ESP32 asli memakai pengaturan_alat.h.
# Pemakaian: ./upload.sh                         (port dicari otomatis)
#            ./upload.sh /dev/cu.usbserial-0001  (port ditulis sendiri, Mac)
#            ./upload.sh COM3                    (port ditulis sendiri, Windows)
# Di Windows jalankan lewat Git Bash (ikut terpasang bersama Git for Windows).
# compile.sh tetap dipakai untuk simulasi Wokwi dan tidak membaca pengaturan_alat.h.
set -e
cd "$(dirname "$0")"

if [ ! -f pengaturan_alat.h ]; then
  echo "pengaturan_alat.h belum ada. Salin pengaturan_alat.contoh.h menjadi pengaturan_alat.h lalu isi."
  exit 1
fi
if grep -q '"NAMA_WIFI"' pengaturan_alat.h; then
  echo "WIFI_SSID di pengaturan_alat.h masih NAMA_WIFI. Isi dulu dengan nama WiFi lab."
  exit 1
fi
if grep -q '"ISI_TOKEN_BOT"' pengaturan_alat.h; then
  echo "Peringatan: BOT_TOKEN belum diisi, pesan hanya tampil di Serial Monitor."
fi

# Slot penerima yang dipilih di PAKAI_CHAT harus sudah diisi
SLOT=$(sed -n 's/^#define PAKAI_CHAT \([0-9]\).*/\1/p' pengaturan_alat.h)
if [ -n "$SLOT" ]; then
  NAMA_SLOT=$(echo "ZACKY DOSEN GRUP" | cut -d' ' -f"$SLOT")
  if grep -q "^#define CHAT_$NAMA_SLOT *\"ISI_CHAT_ID\"" pengaturan_alat.h; then
    echo "PAKAI_CHAT $SLOT dipilih, tapi CHAT_$NAMA_SLOT di pengaturan_alat.h belum diisi."
    exit 1
  fi
  echo "Pesan bot dikirim ke slot $SLOT (CHAT_$NAMA_SLOT)."
fi

PORT="$1"
if [ -z "$PORT" ]; then
  PORT=$(ls /dev/cu.usbserial-* /dev/cu.SLAB_USBtoUART* /dev/cu.wchusbserial* /dev/ttyUSB* 2>/dev/null | head -1 || true)
fi
if [ -z "$PORT" ]; then
  # Windows (dan cadangan untuk sistem lain): tanya arduino-cli port USB yang terpasang
  PORT=$(arduino-cli board list 2>/dev/null | awk '$1 ~ /^COM[0-9]+$/ && /USB/ {print $1; exit}' || true)
fi
if [ -z "$PORT" ]; then
  echo "ESP32 tidak terdeteksi. Colokkan dengan kabel USB data (bukan kabel cas saja),"
  echo "lalu jalankan lagi. Bisa juga tulis nama port: ./upload.sh /dev/cu.usbserial-0001 (Mac)"
  echo "atau ./upload.sh COM3 (Windows, lihat nomornya di Device Manager bagian Ports)."
  echo "Di Windows, kalau port tidak muncul, pasang driver CH340 atau CP210x sesuai chip USB papan."
  exit 1
fi

mkdir -p build_alat/sketch
cp sketch.ino pengaturan_alat.h build_alat/sketch/
arduino-cli compile --fqbn esp32:esp32:esp32 --output-dir build_alat build_alat/sketch
arduino-cli upload -p "$PORT" --fqbn esp32:esp32:esp32 --input-dir build_alat
echo "Upload selesai. Lihat Serial Monitor: arduino-cli monitor -p $PORT -c baudrate=115200"
