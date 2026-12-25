"use client";

// Halaman depan: kotak untuk tiap lab. Lab yang sudah memakai alat bisa dibuka,
// lab lain masih "Segera hadir".
import Link from "next/link";
import { useEffect, useState } from "react";
import { NAMA_STATUS, type DataTersimpan } from "@/lib/data";
import { DAFTAR_LAB, LAB_AKTIF } from "@/lib/lab";
import { Logo } from "./logo";

const BATAS_MATI = 3 * 60_000;
const desimal = (v: number) => v.toLocaleString("id-ID", { minimumFractionDigits: 1, maximumFractionDigits: 1 });

export default function Beranda() {
  const [terkini, setTerkini] = useState<DataTersimpan | null | undefined>(undefined);
  const [galat, setGalat] = useState(false);
  const [sekarang, setSekarang] = useState(0);

  useEffect(() => {
    const muat = async () => {
      try {
        const r = await fetch("/api/terkini", { cache: "no-store" });
        if (!r.ok) throw new Error();
        setTerkini((await r.json()).terkini);
        setGalat(false);
      } catch {
        setGalat(true);
      }
      setSekarang(Date.now());
    };
    const awal = setTimeout(muat, 0);
    const ulang = setInterval(muat, 30_000);
    return () => { clearTimeout(awal); clearInterval(ulang); };
  }, []);

  function ringkasan() {
    if (galat) return <span className="kecil">Data tidak bisa diambil</span>;
    if (terkini === undefined) return <span className="kecil">Memuat...</span>;
    if (terkini === null) return <span className="kecil">Belum ada data</span>;
    if (sekarang - terkini.waktu > BATAS_MATI) return <span className="kecil">Alat tidak mengirim data</span>;
    if (terkini.dalamGagal) return <span className="kecil">Sensor gagal</span>;
    return (
      <>
        <span className={`lencana status-${terkini.status}`}>{NAMA_STATUS[terkini.status]}</span>
        <span className="kecil">{Math.round(terkini.rh)}% &middot; {desimal(terkini.suhu)}°C</span>
      </>
    );
  }

  return (
    <main>
      <header className="kepala">
        <Logo />
        <div>
          <h1>LabGuard</h1>
          <p>Kelembapan dan suhu lab komputer</p>
        </div>
      </header>

      <p className="kecil">Pilih lab untuk melihat kondisi ruangan secara langsung.</p>

      <div className="daftar-lab">
        {DAFTAR_LAB.map((lab) =>
          lab === LAB_AKTIF ? (
            <Link key={lab} href={`/lab/${lab}`} className="kotak-lab aktif">
              <span className="titik-aktif">Aktif</span>
              <span className="nama-lab">Lab {lab}</span>
              <span className="isi-lab">{ringkasan()}</span>
            </Link>
          ) : (
            <div key={lab} className="kotak-lab nanti" aria-disabled="true">
              <span className="nama-lab">Lab {lab}</span>
              <span className="kecil">Segera hadir</span>
            </div>
          ),
        )}
      </div>

      <footer>LabGuard, sistem peringatan dini kelembapan dan suhu.</footer>
    </main>
  );
}
