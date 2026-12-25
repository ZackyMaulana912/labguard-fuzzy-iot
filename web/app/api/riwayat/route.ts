import { connection } from "next/server";
import { ambilRiwayat } from "@/lib/penyimpanan";
import { jawabGalat, jsonTersimpan } from "@/lib/jawaban";

export async function GET() {
  await connection();
  try {
    return jsonTersimpan({ riwayat: await ambilRiwayat() }, 60);
  } catch (e) {
    return jawabGalat(e);
  }
}
