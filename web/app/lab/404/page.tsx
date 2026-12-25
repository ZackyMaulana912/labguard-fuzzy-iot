"use client";

import { useCallback, useEffect, useState } from "react";
import { NAMA_STATUS, type DataTersimpan, type TitikRiwayat } from "@/lib/data";
import Link from "next/link";
import Grafik from "../../grafik";
import { Logo } from "../../logo";
import { LAB_AKTIF } from "@/lib/lab";

const ULANG_TERKINI = 30_000;      // ms
const ULANG_RIWAYAT = 5 * 60_000;
const BATAS_MATI = 3 * 60_000;     // lebih dari ini tanpa data baru = alat dianggap tidak mengirim

const jam = (ms: number) =>
  new Date(ms).toLocaleTimeString("id-ID", { hour: "2-digit", minute: "2-digit", timeZone: "Asia/Jakarta" }) + " WIB";

function lamaLalu(ms: number) {
  const d = Math.max(0, Math.round(ms / 1000));
  if (d < 60) return `${d} detik lalu`;
  if (d < 3600) return `${Math.floor(d / 60)} menit lalu`;
  if (d < 86400) return `${Math.floor(d / 3600)} jam lalu`;
  return `${Math.floor(d / 86400)} hari lalu`;
}

const desimal = (v: number) => v.toLocaleString("id-ID", { minimumFractionDigits: 1, maximumFractionDigits: 1 });

const besarAwal = (s: string) => (s ? s[0].toUpperCase() + s.slice(1) : s);

function arahTren(laju: number, satuan: string) {
  if (Math.abs(laju) < 0.05) return "stabil";
  return `${laju > 0 ? "naik" : "turun"} ${desimal(Math.abs(laju))}${satuan} per menit`;
}

async function ambil<T>(alamat: string): Promise<T> {
  const r = await fetch(alamat, { cache: "no-store" });
  const isi = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(isi.galat ?? `kode HTTP ${r.status}`);
  return isi as T;
}

export default function Halaman() {
  const [terkini, setTerkini] = useState<DataTersimpan | null | undefined>(undefined);
  const [riwayat, setRiwayat] = useState<TitikRiwayat[]>([]);
  const [galat, setGalat] = useState("");
  const [galatRiwayat, setGalatRiwayat] = useState("");
  const [sekarang, setSekarang] = useState(0);   // diisi setelah halaman tampil di HP

  const muatTerkini = useCallback(async () => {
    try {
      const isi = await ambil<{ terkini: DataTersimpan | null }>("/api/terkini");
      setTerkini(isi.terkini);
      setSekarang(Date.now());
      setGalat("");
    } catch (e) {
      setGalat(`Gagal mengambil data: ${(e as Error).message}`);
    }
  }, []);

  const muatRiwayat = useCallback(async () => {
    try {
      const isi = await ambil<{ riwayat: TitikRiwayat[] }>("/api/riwayat");
      setRiwayat(isi.riwayat);
      setGalatRiwayat("");
    } catch (e) {
      setGalatRiwayat(`Grafik tidak bisa dimuat: ${(e as Error).message}`);
    }
  }, []);

  useEffect(() => {
    // Data pertama diambil setelah halaman tampil, lalu diulang terus
    const awal = setTimeout(() => { setSekarang(Date.now()); muatTerkini(); muatRiwayat(); }, 0);
    const a = setInterval(muatTerkini, ULANG_TERKINI);
    const b = setInterval(muatRiwayat, ULANG_RIWAYAT);
    const c = setInterval(() => setSekarang(Date.now()), 5_000);
    // Saat HP dibuka lagi setelah layar mati, langsung ambil data baru
    const muncul = () => { if (document.visibilityState === "visible") { muatTerkini(); setSekarang(Date.now()); } };
    document.addEventListener("visibilitychange", muncul);
    return () => { clearTimeout(awal); clearInterval(a); clearInterval(b); clearInterval(c); document.removeEventListener("visibilitychange", muncul); };
  }, [muatTerkini, muatRiwayat]);

  const d = terkini;
  const umur = d ? sekarang - d.waktu : 0;
  const mati = d ? umur > BATAS_MATI : false;

  return (
    <main>
      <Link href="/" className="kembali">&larr; Semua lab</Link>
      <header className="kepala">
        <Logo />
        <div>
          <h1>Lab {LAB_AKTIF}</h1>
          <p>LabGuard, kelembapan dan suhu ruangan</p>
        </div>
      </header>

      {galat && <div className="galat">{galat}</div>}

      {d === undefined && !galat && <div className="kartu">Memuat data...</div>}
      {d === null && <div className="kartu">Belum ada data dari alat. Pastikan alat menyala dan tersambung WiFi.</div>}

      {d && (
        <>
          {mati && (
            <div className="peringatan">
              Alat tidak mengirim data sejak {jam(d.waktu)} ({lamaLalu(umur)}). Angka di bawah adalah data terakhir,
              bukan keadaan sekarang.
            </div>
          )}

          {d.dalamGagal ? (
            <section className="kartu status status-mati">
              <div className="label">Sensor gagal</div>
              <div className="sebab">Sensor dalam tidak terbaca. Angka di bawah adalah bacaan terakhir.</div>
            </section>
          ) : (
            <section className={`kartu status ${mati ? "status-mati" : `status-${d.status}`}`}>
              <div className="kecil" style={{ color: "inherit", opacity: 0.85 }}>Kondisi udara</div>
              <div className="label">{NAMA_STATUS[d.status]}</div>
              <div className="sebab">{d.penyebab ? besarAwal(d.penyebab) : "Kelembapan dan suhu dalam batas nyaman."}</div>
            </section>
          )}

          <p className="segar">Diperbarui {lamaLalu(umur)} ({jam(d.waktu)})</p>

          <div className="dua">
            <section className="kartu">
              <h2>Dalam</h2>
              <div className="angka">{Math.round(d.rh)}<small>%</small></div>
              <div className="angka">{desimal(d.suhu)}<small>°C</small></div>
            </section>
            <section className="kartu">
              <h2>Luar</h2>
              {d.rhLuar === null || d.suhuLuar === null ? (
                <p className="kecil">Sensor luar tidak terbaca</p>
              ) : (
                <>
                  <div className="angka">{Math.round(d.rhLuar)}<small>%</small></div>
                  <div className="angka">{desimal(d.suhuLuar)}<small>°C</small></div>
                </>
              )}
            </section>
          </div>

          <section className="kartu">
            <h2>Saran</h2>
            <p>{d.saran}</p>
          </section>

          <section className="kartu">
            <h2>Prediksi 30 menit</h2>
            <p>{teksPrediksi(d)}</p>
            {d.trenSiap && (
              <p className="kecil" style={{ marginTop: 6 }}>
                Kelembapan {arahTren(d.lajuRH, "%")}, suhu {arahTren(d.lajuSuhu, "°C")}.
              </p>
            )}
          </section>
        </>
      )}

      {galatRiwayat && <div className="galat">{galatRiwayat}</div>}
      {riwayat.length > 1 && (
        <>
          <Grafik judul="Kelembapan dalam, 24 jam" satuan="%" titik={riwayat} kolom={1}
                  batas={[40, 60]} rentang={[20, 100]} />
          <Grafik judul="Suhu dalam, 24 jam" satuan="°C" titik={riwayat} kolom={2}
                  batas={[23, 26]} rentang={[15, 40]} />
        </>
      )}

      <footer>
        Data dari alat LabGuard, dikirim tiap 1 menit. Halaman ini memperbarui sendiri.
        <br />Area abu-abu di grafik = batas nyaman Permenkes 48/2016.
      </footer>
    </main>
  );
}

function teksPrediksi(d: DataTersimpan) {
  if (!d.trenSiap) return "Data tren belum cukup. Tunggu sekitar 1 menit setelah alat menyala.";
  if (d.status === 2) return "Ruangan sudah BAHAYA sekarang.";
  if (d.prediksi > 0) return `Masuk BAHAYA dalam sekitar ${d.prediksi} menit jika tren sekarang berlanjut.`;
  if (d.prediksiDipastikan) return "Ada tanda menuju BAHAYA, sedang dipastikan.";
  return "Tidak ada tanda akan masuk BAHAYA dalam 30 menit ke depan.";
}
