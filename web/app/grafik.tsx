// Grafik garis sederhana (SVG) untuk riwayat 24 jam. Garis hitam, batas nyaman abu-abu.
import type { TitikRiwayat } from "@/lib/data";

const L = 340, T = 150, KIRI = 30, BAWAH = 20, ATAS = 8, KANAN = 6;
const PUTUS = 3 * 60_000;   // jeda lebih dari 3 menit = alat mati, garis diputus

type Props = {
  judul: string; satuan: string; titik: TitikRiwayat[]; kolom: 1 | 2;
  batas: [number, number]; rentang: [number, number];
};

export default function Grafik({ judul, satuan, titik, kolom, batas, rentang }: Props) {
  const akhir = titik[titik.length - 1][0];
  const awal = akhir - 24 * 3600_000;
  const nilai = titik.map((t) => t[kolom]);
  // Rentang sumbu: bawaan, diperlebar jika ada nilai di luar
  const yMin = Math.floor(Math.min(rentang[0], ...nilai) / 5) * 5;
  const yMax = Math.ceil(Math.max(rentang[1], ...nilai) / 5) * 5;
  const x = (ms: number) => KIRI + ((ms - awal) / (akhir - awal)) * (L - KIRI - KANAN);
  const y = (v: number) => ATAS + (1 - (v - yMin) / (yMax - yMin)) * (T - ATAS - BAWAH);

  let jalur = "";
  titik.forEach((t, i) => {
    if (t[0] < awal) return;
    const baru = i === 0 || t[0] - titik[i - 1][0] > PUTUS || titik[i - 1][0] < awal;
    jalur += `${baru ? "M" : "L"}${x(t[0]).toFixed(1)},${y(t[kolom]).toFixed(1)}`;
  });

  const garisY: number[] = [];
  const langkah = yMax - yMin > 40 ? 20 : 5;
  for (let v = Math.ceil(yMin / langkah) * langkah; v <= yMax; v += langkah) garisY.push(v);

  // Tanda jam tiap 6 jam, dihitung dalam WIB
  const tandaX: number[] = [];
  const enamJam = 6 * 3600_000, wib = 7 * 3600_000;
  for (let ms = Math.ceil((awal + wib) / enamJam) * enamJam - wib; ms <= akhir; ms += enamJam) tandaX.push(ms);
  const jam = (ms: number) =>
    new Date(ms).toLocaleTimeString("id-ID", { hour: "2-digit", minute: "2-digit", timeZone: "Asia/Jakarta" });

  const terakhir = titik[titik.length - 1][kolom];
  return (
    <section className="kartu grafik">
      <div className="judul">
        <h2>{judul}</h2>
        <span className="kecil">sekarang {kolom === 1 ? Math.round(terakhir) : terakhir.toLocaleString("id-ID", { minimumFractionDigits: 1, maximumFractionDigits: 1 })}{satuan}</span>
      </div>
      <svg viewBox={`0 0 ${L} ${T}`} role="img" aria-label={judul}>
        <rect x={KIRI} y={y(batas[1])} width={L - KIRI - KANAN} height={y(batas[0]) - y(batas[1])} fill="#e3e3e3" />
        {garisY.map((v) => (
          <g key={v}>
            <line x1={KIRI} x2={L - KANAN} y1={y(v)} y2={y(v)} stroke="#cccccc" strokeWidth="0.6" />
            <text x={KIRI - 4} y={y(v) + 3.5} fontSize="10" textAnchor="end" fill="#444">{v}</text>
          </g>
        ))}
        {tandaX.map((ms) => (
          <text key={ms} x={Math.min(x(ms), L - KANAN)} y={T - 5} fontSize="10" fill="#444"
                textAnchor={x(ms) > L - KANAN - 14 ? "end" : "middle"}>{jam(ms)}</text>
        ))}
        <path d={jalur} fill="none" stroke="#111" strokeWidth="1.6" strokeLinejoin="round" />
      </svg>
    </section>
  );
}
