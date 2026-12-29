// Bentuk data yang dikirim alat LabGuard (ESP32) tiap 1 menit.
// Status, penyebab, dan saran dihitung di alat (fuzzy), web hanya menampilkan,
// supaya isinya selalu sama dengan LCD dan bot Telegram.

export type DataAlat = {
  rh: number;                 // kelembapan dalam (%)
  suhu: number;               // suhu dalam (C)
  rhLuar: number | null;      // null = sensor luar tidak terbaca
  suhuLuar: number | null;
  status: 0 | 1 | 2;          // 0 AMAN, 1 WASPADA, 2 BAHAYA
  penyebab: string;
  saran: string;
  prediksi: number;           // menit ke BAHAYA, -1 = tidak ada
  prediksiDipastikan: boolean;
  trenSiap: boolean;
  lajuRH: number;             // per menit
  lajuSuhu: number;
  dalamGagal: boolean;        // sensor dalam gagal, angka di atas adalah data terakhir
  nyala: number;              // lama menyala (detik)
  rssi: number;               // kekuatan WiFi (dBm)
  // Untuk melacak gangguan alat dari jauh (tidak ditampilkan di halaman). Tidak wajib,
  // supaya alat versi lama tetap diterima.
  pemantauan?: PemantauanAlat;
};

export type PemantauanAlat = {
  restart: number;            // restart sejak listrik menyala (watchdog, error, tombol)
  restartWatchdog: number;
  gagalWeb: number;           // kiriman web gagal sejak menyala
  kodeGagalWeb: number;       // kode gagal terakhir, 0 = belum pernah
  gagalBot: number;           // permintaan Telegram gagal sejak menyala
  kodeGagalBot: number;
  kirimWebTerlama: number;    // detik
};

export type DataTersimpan = DataAlat & { waktu: number };   // waktu diterima server (ms)

// Satu titik grafik: [waktu ms, rh, suhu, status]
export type TitikRiwayat = [number, number, number, number];

export const NAMA_STATUS = ["AMAN", "WASPADA", "BAHAYA"] as const;

const angka = (v: unknown, min: number, max: number) =>
  typeof v === "number" && Number.isFinite(v) && v >= min && v <= max;
const angkaAtauNull = (v: unknown, min: number, max: number) => v === null || angka(v, min, max);
const teks = (v: unknown) => typeof v === "string" && v.length <= 400;
const cacah = (v: unknown) => angka(v, 0, 1e9) && Number.isInteger(v);
const kodeHttp = (v: unknown) => angka(v, -1000, 1000) && Number.isInteger(v);

// Angka pemantauan dari alat versi baru. Hanya disimpan jika semuanya ada dan masuk akal.
function periksaPemantauan(x: Record<string, unknown>): PemantauanAlat | undefined {
  const cocok =
    cacah(x.restart) && cacah(x.restartWatchdog) && cacah(x.gagalWeb) && kodeHttp(x.kodeGagalWeb) &&
    cacah(x.gagalBot) && kodeHttp(x.kodeGagalBot) && angka(x.kirimWebTerlama, 0, 1e6);
  if (!cocok) return undefined;
  return {
    restart: x.restart as number, restartWatchdog: x.restartWatchdog as number,
    gagalWeb: x.gagalWeb as number, kodeGagalWeb: x.kodeGagalWeb as number,
    gagalBot: x.gagalBot as number, kodeGagalBot: x.kodeGagalBot as number,
    kirimWebTerlama: x.kirimWebTerlama as number,
  };
}

// Menolak data yang tidak masuk akal, supaya halaman tidak menampilkan angka aneh.
export function periksaData(d: unknown): DataAlat | null {
  if (typeof d !== "object" || d === null) return null;
  const x = d as Record<string, unknown>;
  const cocok =
    angka(x.rh, 0, 100) && angka(x.suhu, -40, 80) &&
    angkaAtauNull(x.rhLuar, 0, 100) && angkaAtauNull(x.suhuLuar, -40, 80) &&
    (x.status === 0 || x.status === 1 || x.status === 2) &&
    teks(x.penyebab) && teks(x.saran) &&
    angka(x.prediksi, -1, 1000) && typeof x.prediksiDipastikan === "boolean" &&
    typeof x.trenSiap === "boolean" && angka(x.lajuRH, -100, 100) && angka(x.lajuSuhu, -100, 100) &&
    typeof x.dalamGagal === "boolean" && angka(x.nyala, 0, 1e9) && angka(x.rssi, -150, 0);
  if (!cocok) return null;
  const pemantauan = periksaPemantauan(x);
  return {
    rh: x.rh as number, suhu: x.suhu as number,
    rhLuar: x.rhLuar as number | null, suhuLuar: x.suhuLuar as number | null,
    status: x.status as 0 | 1 | 2, penyebab: x.penyebab as string, saran: x.saran as string,
    prediksi: x.prediksi as number, prediksiDipastikan: x.prediksiDipastikan as boolean,
    trenSiap: x.trenSiap as boolean, lajuRH: x.lajuRH as number, lajuSuhu: x.lajuSuhu as number,
    dalamGagal: x.dalamGagal as boolean, nyala: x.nyala as number, rssi: x.rssi as number,
    ...(pemantauan ? { pemantauan } : {}),
  };
}
