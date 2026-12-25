// Tempat menyimpan data: Upstash Redis (dipasang lewat Vercel Marketplace).
// Saat dicoba di komputer sendiri tanpa Redis, data disimpan di memori saja.
import { Redis } from "@upstash/redis";
import type { DataTersimpan, TitikRiwayat } from "./data";

const KUNCI_TERKINI = "labguard:terkini";
const KUNCI_RIWAYAT = "labguard:riwayat";
export const JUMLAH_RIWAYAT = 1440;   // 24 jam, 1 titik per menit
const KUNCI_JEDA = "labguard:jeda";
export const JEDA_KIRIM = 20;         // detik. Alat mengirim tiap 60 detik; lebih sering dari ini ditolak

const url = process.env.KV_REST_API_URL ?? process.env.UPSTASH_REDIS_REST_URL;
const token = process.env.KV_REST_API_TOKEN ?? process.env.UPSTASH_REDIS_REST_TOKEN;
const redis = url && token ? new Redis({ url, token }) : null;

export class PenyimpananBelumDiatur extends Error {}

// Penyimpanan memori hanya untuk uji di komputer sendiri (npm run dev).
const memori = globalThis as unknown as {
  labguard?: { terkini: DataTersimpan | null; riwayat: TitikRiwayat[]; terakhirKirim: number };
};
function pakaiMemori() {
  if (process.env.NODE_ENV === "production") throw new PenyimpananBelumDiatur();
  memori.labguard ??= { terkini: null, riwayat: [], terakhirKirim: 0 };
  return memori.labguard;
}

// Paling banyak 1 kiriman tiap JEDA_KIRIM detik. Seandainya kunci alat bocor, data palsu
// tetap tidak bisa membanjiri grafik. Mengembalikan false jika harus ditolak.
export async function bolehKirim(): Promise<boolean> {
  if (!redis) {
    const m = pakaiMemori(), kini = Date.now();
    if (kini - m.terakhirKirim < JEDA_KIRIM * 1000) return false;
    m.terakhirKirim = kini;
    return true;
  }
  // SET NX EX: hanya berhasil jika kunci jeda belum ada (1 perintah Redis)
  return (await redis.set(KUNCI_JEDA, 1, { nx: true, ex: JEDA_KIRIM })) === "OK";
}

export async function simpan(d: DataTersimpan) {
  const titik: TitikRiwayat = [d.waktu, d.rh, d.suhu, d.status];
  if (!redis) {
    const m = pakaiMemori();
    m.terkini = d;
    m.riwayat.unshift(titik);
    m.riwayat.length = Math.min(m.riwayat.length, JUMLAH_RIWAYAT);
    return;
  }
  // 3 perintah per kiriman (1 kiriman per menit), jauh di bawah batas gratis Upstash
  await redis.pipeline()
    .set(KUNCI_TERKINI, d)
    .lpush(KUNCI_RIWAYAT, titik)
    .ltrim(KUNCI_RIWAYAT, 0, JUMLAH_RIWAYAT - 1)
    .exec();
}

export async function ambilTerkini(): Promise<DataTersimpan | null> {
  if (!redis) return pakaiMemori().terkini;
  return (await redis.get<DataTersimpan>(KUNCI_TERKINI)) ?? null;
}

// Urut dari yang paling lama ke paling baru
export async function ambilRiwayat(): Promise<TitikRiwayat[]> {
  const isi = redis ? await redis.lrange<TitikRiwayat>(KUNCI_RIWAYAT, 0, JUMLAH_RIWAYAT - 1) : pakaiMemori().riwayat;
  return [...isi].reverse();
}
