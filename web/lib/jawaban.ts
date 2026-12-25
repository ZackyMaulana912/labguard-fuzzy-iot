import { PenyimpananBelumDiatur } from "./penyimpanan";

// Jawaban GET disimpan sebentar di CDN Vercel. Berapa pun jumlah orang yang membuka
// halaman, Redis hanya dibaca paling sering sekali per masaSimpan detik.
export function jsonTersimpan(isi: unknown, masaSimpan: number) {
  return Response.json(isi, {
    headers: { "Cache-Control": `public, max-age=0, s-maxage=${masaSimpan}, stale-while-revalidate=${masaSimpan}` },
  });
}

export function jawabGalat(e: unknown) {
  if (e instanceof PenyimpananBelumDiatur)
    return Response.json({ galat: "Penyimpanan data belum diatur di Vercel (Upstash Redis)." }, { status: 503 });
  console.error(e);
  return Response.json({ galat: "Gagal membaca penyimpanan data." }, { status: 500 });
}
