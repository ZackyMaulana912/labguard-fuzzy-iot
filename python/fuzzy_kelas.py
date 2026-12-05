"""
Uji logika fuzzy: Sistem Peringatan Kelembapan dan Suhu Lab Komputer
Jalankan: python3 fuzzy_kelas.py
Hasil (folder output/): grafik fungsi keanggotaan, grafik permukaan, tabel uji
"""
import os
import numpy as np
import skfuzzy as fuzz
from skfuzzy import control as ctrl
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "output")
os.makedirs(OUT, exist_ok=True)

# ---------------- Variabel ----------------
rh = ctrl.Antecedent(np.arange(0, 100.1, 0.1), "kelembapan")   # %
suhu = ctrl.Antecedent(np.arange(10, 40.01, 0.1), "suhu")      # derajat C
status = ctrl.Consequent(np.arange(0, 101, 1), "status", defuzzify_method="centroid")

rh["kering"] = fuzz.trapmf(rh.universe, [0, 0, 35, 45])
rh["normal"] = fuzz.trapmf(rh.universe, [35, 45, 50, 60])
rh["tinggi"] = fuzz.trimf(rh.universe, [50, 65, 80])
rh["sangat_tinggi"] = fuzz.trapmf(rh.universe, [70, 80, 100, 100])

suhu["dingin"] = fuzz.trapmf(suhu.universe, [10, 10, 20, 23])
suhu["nyaman"] = fuzz.trapmf(suhu.universe, [20, 23, 26, 29])
suhu["panas"] = fuzz.trapmf(suhu.universe, [26, 29, 40, 40])

status["aman"] = fuzz.trapmf(status.universe, [0, 0, 25, 45])
status["waspada"] = fuzz.trimf(status.universe, [30, 50, 70])
status["bahaya"] = fuzz.trapmf(status.universe, [55, 75, 100, 100])

# ---------------- 12 aturan (sama persis dengan sketch.ino) ----------------
#                 suhu dingin  suhu nyaman  suhu panas
# RH kering        waspada      waspada      bahaya
# RH normal        waspada      aman         waspada
# RH tinggi        waspada      waspada      bahaya
# RH sangat tinggi bahaya       bahaya       bahaya
RULES = [
    ("kering", "dingin", "waspada"),
    ("kering", "nyaman", "waspada"),
    ("kering", "panas", "bahaya"),
    ("normal", "dingin", "waspada"),
    ("normal", "nyaman", "aman"),
    ("normal", "panas", "waspada"),
    ("tinggi", "dingin", "waspada"),
    ("tinggi", "nyaman", "waspada"),
    ("tinggi", "panas", "bahaya"),
    ("sangat_tinggi", "dingin", "bahaya"),
    ("sangat_tinggi", "nyaman", "bahaya"),
    ("sangat_tinggi", "panas", "bahaya"),
]
sistem = ctrl.ControlSystem([ctrl.Rule(rh[a] & suhu[b], status[c]) for a, b, c in RULES])


def hitung(kelembapan, suhu_c):
    sim = ctrl.ControlSystemSimulation(sistem)
    sim.input["kelembapan"] = float(np.clip(kelembapan, 0, 100))
    sim.input["suhu"] = float(np.clip(suhu_c, 10, 40))
    sim.compute()
    return sim.output["status"]


def label(nilai):
    if nilai >= 65:
        return "BAHAYA"
    if nilai >= 35:
        return "WASPADA"
    return "AMAN"


# Titik uji, juga dipakai untuk membandingkan dengan hasil kode ESP32
TITIK_UJI = [(45, 24), (55, 25), (62, 24), (68, 25), (58, 30),
             (75, 24), (85, 24), (72, 30), (90, 33), (50, 18),
             (20, 24), (35, 24), (25, 31), (50, 45), (70, 19), (50, 27.5)]

if __name__ == "__main__":
    fig, ax = plt.subplots(3, 1, figsize=(8, 9))
    for a, var, judul in zip(ax, [rh, suhu, status],
                             ["Kelembapan (%)", "Suhu (C)", "Status ruangan (0 sampai 100)"]):
        for (nama, term), gaya in zip(var.terms.items(), ["-", "--", ":", "-."]):
            a.plot(var.universe, term.mf, gaya, color="black",
                   label=nama.replace("_", " "), linewidth=1.8)
        a.set_title(judul)
        a.set_ylim(-0.05, 1.05)
        a.legend(loc="center right")
        a.grid(alpha=0.3)
    plt.tight_layout()
    plt.savefig(os.path.join(OUT, "fungsi_keanggotaan.png"), dpi=150)
    plt.close()

    xs = np.linspace(0, 100, 51)
    ys = np.linspace(10, 40, 61)
    Z = np.array([[hitung(x, y) for x in xs] for y in ys])
    fig = plt.figure(figsize=(7, 5))
    a = fig.add_subplot(projection="3d")
    X, Y = np.meshgrid(xs, ys)
    a.plot_surface(X, Y, Z, cmap="Greys", edgecolor="none", vmin=0, vmax=100)
    a.view_init(35, -130)   # dari sudut ini lembah AMAN di tengah tidak tertutup
    a.set_xlabel("Kelembapan (%)")
    a.set_ylabel("Suhu (C)")
    a.set_zlabel("Status")
    a.set_title("Permukaan keputusan fuzzy")
    plt.tight_layout()
    plt.savefig(os.path.join(OUT, "permukaan_fuzzy.png"), dpi=150)
    plt.close()

    baris = ["kelembapan,suhu,nilai_status,label"]
    print(f"{'RH%':>5s} {'Suhu':>6s} {'Nilai':>7s}  Status")
    for r, c in TITIK_UJI:
        v = hitung(r, c)
        print(f"{r:5.0f} {c:6.1f} {v:7.2f}  {label(v)}")
        baris.append(f"{r},{c},{v:.2f},{label(v)}")
    with open(os.path.join(OUT, "hasil_uji.csv"), "w") as f:
        f.write("\n".join(baris) + "\n")
    print("\nGrafik dan tabel tersimpan di folder output/")
