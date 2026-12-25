import { connection } from "next/server";
import { ambilTerkini } from "@/lib/penyimpanan";
import { jawabGalat, jsonTersimpan } from "@/lib/jawaban";

export async function GET() {
  await connection();
  try {
    return jsonTersimpan({ terkini: await ambilTerkini(), sekarang: Date.now() }, 15);
  } catch (e) {
    return jawabGalat(e);
  }
}
