"""
Menggambar rangkaian dari wokwi/diagram.json menjadi gambar/rangkaian_wokwi.png.
Letak komponen dan jalur kabel diambil langsung dari diagram.json, jadi gambarnya
selalu sama dengan rangkaian di Wokwi. Bentuk komponen disederhanakan, hitam dan abu-abu.
Jalankan dari root repo: python/.venv/bin/python tools/gambar_rangkaian.py
"""
import json
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import Circle, FancyBboxPatch, Rectangle  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KELUAR = os.path.join(ROOT, "gambar", "rangkaian_wokwi.png")

# Ukuran dan letak pin komponen Wokwi (piksel), dari wokwi-boards dan wokwi-elements
MM = 96 / 25.4
UKURAN = {
    "board-esp32-devkit-c-v4": (27.9 * MM, 56.628 * MM),
    "wokwi-dht22": (15.1 * MM, 30.885 * MM),
    "wokwi-lcd1602": (80 * MM, 36 * MM),
    "wokwi-led": (40, 50),
    "wokwi-resistor": (15.645 * MM, 3 * MM),
    "wokwi-buzzer": (17 * MM, 20 * MM),
    "wokwi-pushbutton": (17.802 * MM, 12 * MM),
}
ESP_KIRI = ["3V3", "EN", "VP", "VN", "34", "35", "32", "33", "25", "26", "27", "14", "12", "GND.1",
            "13", "D2", "D3", "CMD", "5V"]
ESP_KANAN = ["GND.2", "23", "22", "TX", "RX", "21", "GND.3", "19", "18", "5", "17", "16", "4", "0",
             "2", "15", "D1", "D0", "CLK"]
PIN = {
    "board-esp32-devkit-c-v4": {**{n: (1.22 * MM, (7.62 + 2.54 * i) * MM) for i, n in enumerate(ESP_KIRI)},
                                **{n: (26.66 * MM, (7.62 + 2.54 * i) * MM) for i, n in enumerate(ESP_KANAN)}},
    "wokwi-dht22": {"VCC": (15, 114.9), "SDA": (24.5, 114.9), "NC": (34.1, 114.9), "GND": (43.8, 114.9)},
    "wokwi-lcd1602": {"GND": (4, 32), "VCC": (4, 41.5), "SDA": (4, 51), "SCL": (4, 60.5)},
    "wokwi-led": {"A": (25, 42), "C": (15, 42)},
    "wokwi-resistor": {"1": (0, 5.65), "2": (58.8, 5.65)},
    "wokwi-buzzer": {"1": (27, 84), "2": (37, 84)},
    "wokwi-pushbutton": {"1.l": (0, 13), "2.l": (0, 32), "1.r": (67, 13), "2.r": (67, 32)},
}
NAMA = {
    "dhtDalam": "DHT22 dalam ruang\n(kelembapan dan suhu)", "dhtLuar": "DHT22 luar ruang\n(untuk saran)",
    "tombol": "Tombol", "ledHijau": "AMAN", "ledKuning": "WASPADA", "ledMerah": "BAHAYA",
    "buzzer": "Buzzer", "lcd": "LCD 16x2 I2C",
}
ISI_LED = {"ledHijau": "white", "ledKuning": "#bdbdbd", "ledMerah": "#6e6e6e"}

d = json.load(open(os.path.join(ROOT, "wokwi", "diagram.json")))
B = {p["id"]: p for p in d["parts"]}


def posisiPin(p, nama):
    w, h = UKURAN[p["type"]]
    px, py = PIN[p["type"]][nama]
    if p["type"] == "wokwi-led" and p.get("attrs", {}).get("flip"):
        px = {"A": 15, "C": 25}[nama]
    rot = p.get("rotate", 0) % 360
    dx, dy = px - w / 2, py - h / 2
    if rot == 90:
        dx, dy = -dy, dx
    elif rot == 180:
        dx, dy = -dx, -dy
    elif rot == 270:
        dx, dy = dy, -dx
    return p["left"] + w / 2 + dx, p["top"] + h / 2 + dy


def kotak(p):
    w, h = UKURAN[p["type"]]
    cx, cy = p["left"] + w / 2, p["top"] + h / 2
    if p.get("rotate", 0) % 180 == 90:
        w, h = h, w
    return cx - w / 2, cy - h / 2, w, h


def pin(nama):
    bagian, kaki = nama.split(":")
    return posisiPin(B[bagian], kaki)


def langkah(x, y, instruksi):
    pts = [(x, y)]
    for ins in instruksi:
        v = float(ins[1:])
        x, y = (x + v, y) if ins[0] == "h" else (x, y + v)
        pts.append((x, y))
    return pts


def jalur(a, b, instruksi):
    # Instruksi sebelum "*" berangkat dari pin asal, sesudahnya dari pin tujuan
    if "*" in instruksi:
        i = instruksi.index("*")
        awal, akhir = instruksi[:i], instruksi[i + 1:]
    else:
        awal, akhir = instruksi, []
    pa = langkah(*pin(a), awal)
    pb = langkah(*pin(b), akhir)[::-1]
    (x1, y1), (x2, y2) = pa[-1], pb[0]
    tengah = [] if abs(x1 - x2) < 0.5 or abs(y1 - y2) < 0.5 else [(x2, y1)]
    return pa + tengah + pb


fig, ax = plt.subplots(figsize=(13, 9.5))
ax.set_aspect("equal")
ax.axis("off")

# Kabel digambar dulu supaya komponen menutupi ujungnya
for a, b, warna, instruksi in d["connections"]:
    if "$serialMonitor" in a + b:
        continue
    xs, ys = zip(*jalur(a, b, instruksi))
    ax.plot(xs, ys, color="black", lw=1.6, solid_capstyle="round", zorder=1)

for p in d["parts"]:
    x, y, w, h = kotak(p)
    t, i = p["type"], p["id"]
    if t == "board-esp32-devkit-c-v4":
        ax.add_patch(Rectangle((x, y), w, h, fc="#d9d9d9", ec="black", lw=1.4, zorder=2))
        ax.add_patch(Rectangle((x + w * 0.2, y + 4), w * 0.6, 22, fc="white", ec="black", lw=0.8, zorder=3))
        ax.text(x + w / 2, y + 15, "antena", ha="center", va="center", fontsize=6, zorder=4)
        ax.add_patch(Rectangle((x + w * 0.32, y + h - 6), w * 0.36, 12, fc="white", ec="black", lw=0.8, zorder=3))
        ax.text(x + w / 2, y + h + 12, "USB", ha="center", va="top", fontsize=6.5)
        ax.text(x + w / 2, y + h / 2, "ESP32", ha="center", va="center", fontsize=13, fontweight="bold",
                rotation=90, zorder=4)
        dipakai = {k.split(":")[1] for c in d["connections"] if "$serialMonitor" not in c[0] + c[1]
                   for k in c[:2] if k.startswith("esp:")}
        for n in ESP_KIRI + ESP_KANAN:
            px, py = posisiPin(p, n)
            aktif = n in dipakai
            ax.plot(px, py, "o", ms=4 if aktif else 2.5, color="black" if aktif else "#8c8c8c", zorder=5)
            if aktif:
                kiri = n in ESP_KIRI
                ax.text(px + (5 if kiri else -5), py, n.split(".")[0], ha="left" if kiri else "right",
                        va="center", fontsize=6.5, fontweight="bold", zorder=5)
    elif t == "wokwi-lcd1602":
        ax.add_patch(Rectangle((x, y), w, h, fc="#cfcfcf", ec="black", lw=1.4, zorder=2))
        ax.add_patch(Rectangle((x + w * 0.1, y + h * 0.22), w * 0.82, h * 0.5, fc="#4d4d4d", ec="black", zorder=3))
        for k, teks in enumerate(["Udara: AMAN", "Ruangan nyaman"]):
            ax.text(x + w * 0.13, y + h * (0.36 + 0.22 * k), teks, color="white", family="monospace",
                    fontsize=10, va="center", zorder=4)
        ax.text(x + w / 2, y + h * 0.86, NAMA[i], ha="center", va="center", fontsize=8, zorder=4)
    elif t == "wokwi-dht22":
        ax.add_patch(Rectangle((x, y + 6), w, h - 6, fc="white", ec="black", lw=1.2, zorder=2))
        for k in range(6):
            yy = y + h * (0.3 + 0.1 * k)
            ax.plot([x + w * 0.2, x + w * 0.8], [yy, yy], color="black", lw=0.7, zorder=3)
        for n in ("VCC", "SDA", "GND"):
            px, py = posisiPin(p, n)
            ax.plot([px, px], [py, y + 6], color="black", lw=1.6, zorder=2)
        if i == "dhtLuar":
            ax.text(x - 18, y + h / 2, NAMA[i], ha="right", va="center", fontsize=7.5,
                    bbox=dict(fc="white", ec="none", pad=1), zorder=6)
        else:
            ax.text(x + w / 2, y + h + 6, NAMA[i], ha="center", va="top", fontsize=7.5)
    elif t == "wokwi-led":
        cx, cy = x + w / 2, y + h * 0.62
        for n in ("A", "C"):
            px, py = posisiPin(p, n)
            ax.plot([px, px], [py, cy], color="black", lw=1.2, zorder=2)
        ax.add_patch(Circle((cx, cy), 11, fc=ISI_LED[i], ec="black", lw=1.2, zorder=3))
        ax.text(cx, cy + 16, NAMA[i], ha="center", va="top", fontsize=6.5)
    elif t == "wokwi-resistor":
        (ax1, ay), (ax2, _) = posisiPin(p, "1"), posisiPin(p, "2")
        ax.plot([ax1, ax2], [ay, ay], color="black", lw=1.2, zorder=2)
        ax.add_patch(Rectangle((x + w * 0.2, y - 1), w * 0.6, h + 2, fc="white", ec="black", lw=1, zorder=3))
        ax.text(x + w / 2, y - 3, "220 ohm", ha="center", va="bottom", fontsize=5.5)
    elif t == "wokwi-buzzer":
        cx, cy = x + w / 2, y + w / 2
        for n in ("1", "2"):
            px, py = posisiPin(p, n)
            ax.plot([px, px], [py, cy], color="black", lw=1.2, zorder=2)
        ax.add_patch(Circle((cx, cy), w / 2, fc="#3c3c3c", ec="black", zorder=3))
        ax.add_patch(Circle((cx, cy), 5, fc="white", ec="black", zorder=4))
        ax.text(cx, y - 4, NAMA[i], ha="center", va="bottom", fontsize=7.5)
    elif t == "wokwi-pushbutton":
        for n in ("1.l", "2.l", "1.r", "2.r"):
            px, py = posisiPin(p, n)
            ax.plot([px, x + w / 2], [py, py], color="black", lw=1.2, zorder=2)
        ax.add_patch(FancyBboxPatch((x + 8, y), w - 16, h, boxstyle="round,pad=0,rounding_size=3",
                                    fc="#d9d9d9", ec="black", lw=1.2, zorder=3))
        ax.add_patch(Circle((x + w / 2, y + h / 2), h * 0.3, fc="#6e6e6e", ec="black", zorder=4))
        ax.text(x + w / 2, y - 4, NAMA[i] + "\n(ganti halaman, tahan 5 detik: restart)",
                ha="center", va="bottom", fontsize=6.5)

xs = [kotak(p)[0] for p in d["parts"]] + [kotak(p)[0] + kotak(p)[2] for p in d["parts"]]
ys = [kotak(p)[1] for p in d["parts"]] + [kotak(p)[1] + kotak(p)[3] for p in d["parts"]]
for a, b, _, ins in d["connections"]:
    if "$serialMonitor" not in a + b:
        for px, py in jalur(a, b, ins):
            xs.append(px)
            ys.append(py)
ax.set_xlim(min(xs) - 40, max(xs) + 40)
ax.set_ylim(max(ys) + 40, min(ys) - 50)
ax.set_title("Rangkaian prototipe (digambar dari wokwi/diagram.json)", fontsize=12, fontweight="bold")
os.makedirs(os.path.dirname(KELUAR), exist_ok=True)
plt.savefig(KELUAR, dpi=130, bbox_inches="tight", facecolor="white")
print("dibuat", os.path.relpath(KELUAR, ROOT))
