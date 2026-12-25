// Alamat yang dipanggil alat LabGuard tiap 1 menit untuk mengirim data.
// Alat harus menyertakan kunci rahasia (KUNCI_ALAT) di header Authorization.
import { timingSafeEqual } from "node:crypto";
import { periksaData } from "@/lib/data";
import { bolehKirim, JEDA_KIRIM, simpan } from "@/lib/penyimpanan";
import { jawabGalat } from "@/lib/jawaban";

function kunciBenar(header: string | null) {
  const kunci = process.env.KUNCI_ALAT;
  if (!kunci || kunci.length < 16 || !header?.startsWith("Bearer ")) return false;
  const a = Buffer.from(header.slice(7)), b = Buffer.from(kunci);
  return a.length === b.length && timingSafeEqual(a, b);
}

export async function POST(request: Request) {
  if (!process.env.KUNCI_ALAT)
    return Response.json({ galat: "KUNCI_ALAT belum diatur di Vercel." }, { status: 503 });
  if (!kunciBenar(request.headers.get("authorization")))
    return Response.json({ galat: "Kunci salah." }, { status: 401 });
  let isi: unknown;
  try {
    isi = await request.json();
  } catch {
    return Response.json({ galat: "Isi bukan JSON." }, { status: 400 });
  }
  const data = periksaData(isi);
  if (!data) return Response.json({ galat: "Data tidak lengkap atau di luar rentang." }, { status: 400 });
  try {
    if (!(await bolehKirim()))
      return Response.json({ galat: `Terlalu sering. Paling banyak 1 kiriman tiap ${JEDA_KIRIM} detik.` }, { status: 429 });
    await simpan({ ...data, waktu: Date.now() });
  } catch (e) {
    return jawabGalat(e);
  }
  return Response.json({ ok: true });
}
