// Daftar lab di halaman depan. Baru Lab 404 yang memakai alat LabGuard;
// lab lain tampil "Segera hadir". Data dari alat (/api/kirim) dianggap milik LAB_AKTIF.
export const DAFTAR_LAB = ["401", "402", "403", "404", "405"] as const;
export const LAB_AKTIF = "404";
