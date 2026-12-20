#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SoKnob contributors
# SPDX-License-Identifier: Apache-2.0
"""Akkulaufzeit messen: Protokoll des Geräts über WLAN sammeln und je Betriebsmodus auswerten.

Das Gerät braucht eine Firmware mit menuconfig „Akkuprotokoll über WLAN“ (SOKNOB_POWERLOG). Es misst
selbst alle 30 s und bei jedem Moduswechsel (auch im Tiefschlaf, wenn das WLAN aus ist) und hält die
Werte im Speicher. Dieses Skript holt sie regelmäßig ab und hängt sie an eine CSV-Datei an.

  python3 firmware/tools/akkulog.py sammeln --ip 192.0.2.10 --datei akku.csv
      holt jede Minute neue Einträge (Strg+C beendet). Fehlt das Gerät (Tiefschlaf), wird es
      weiter versucht; danach holt das Skript alles Verpasste nach.

  python3 firmware/tools/akkulog.py auswerten akku.csv [--mah 800] [--svg akku.svg]
          [--profil betrieb=1,uhr=3,aus=20] [--ab-min 10]
      je Modus: Dauer, Abnahme von Ladestand und Spannung, geschätzter Strom und Laufzeit.
      --profil rechnet einen Tag aus Stunden je Modus hoch; --svg zeichnet den Verlauf;
      --ab-min lässt die ersten Minuten nach dem Abziehen des USB weg (Einlaufen).

Modi: betrieb, gedimmt, uhr, aus (Display aus, WLAN an); tief nur in älteren Aufzeichnungen (Tiefschlaf, entfernt).
Nur Abschnitte ohne USB zählen (am USB lädt oder hält der Akku).

Strom und Laufzeit sind Schätzungen aus der Entladung, nicht gemessen (der Power-Chip AXP2101 misst
keinen Strom):
  - „%-Methode“: Ladestand des Chips (ganze Prozent, für kurze Abschnitte grob).
  - „Spannungs-Methode“: Akkuspannung über eine typische Kennlinie eines LiPo-Akkus in Prozent
    umgerechnet. Feiner, aber die Kennlinie ist nur typisch; Vergleiche zwischen Modi sind
    verlässlicher als absolute Werte. Die ersten 2 Minuten nach einem Wechsel fallen weg (die
    Spannung springt mit der Last und braucht etwas, bis sie sich setzt).

Nur Standardbibliothek.
"""
from __future__ import annotations

import argparse
import csv
import os
import sys
import time
import urllib.error
import urllib.request

FIELDS = ["seq", "up_s", "unix_s", "modus", "hell", "prozent", "mv", "usb", "laedt", "musik", "rssi", "grund"]
MODES = ["betrieb", "gedimmt", "uhr", "aus", "tief"]
SETTLE_S = 120  # Spannung nach einem Moduswechsel setzen lassen
MIN_SEG_S = 300  # kürzere Abschnitte nicht auswerten

# Typische Ruhespannung eines LiPo-Akkus (V → Ladestand %); unter Last liegt sie etwas tiefer
OCV = [(3.27, 0), (3.61, 5), (3.69, 10), (3.71, 15), (3.73, 20), (3.75, 25), (3.77, 30), (3.79, 35),
       (3.80, 40), (3.82, 45), (3.84, 50), (3.85, 55), (3.87, 60), (3.91, 65), (3.95, 70), (3.98, 75),
       (4.02, 80), (4.08, 85), (4.11, 90), (4.15, 95), (4.20, 100)]


def soc_from_mv(mv: float) -> float:
    v = mv / 1000.0
    if v <= OCV[0][0]:
        return 0.0
    for (v0, s0), (v1, s1) in zip(OCV, OCV[1:]):
        if v <= v1:
            return s0 + (s1 - s0) * (v - v0) / (v1 - v0)
    return 100.0


# ------------------------------------------------------------------ sammeln


def fetch(ip: str, port: int, ab: int) -> tuple[int, list[dict]]:
    url = f"http://{ip}:{port}/akku.csv?ab={ab}"
    with urllib.request.urlopen(url, timeout=10) as r:
        text = r.read().decode("utf-8")
    count = -1
    rows = []
    lines = text.splitlines()
    for line in lines:
        if line.startswith("#"):
            for part in line.split():
                if part.startswith("count="):
                    count = int(part[6:])
    body = [l for l in lines if l and not l.startswith("#")]
    for rec in csv.DictReader(body):
        rows.append(rec)
    return count, rows


def read_state(path: str) -> tuple[int, int]:
    """Letzter Lauf und nächste Nummer aus einer vorhandenen Datei (zum Fortsetzen)."""
    if not os.path.exists(path):
        return 0, 0
    lauf, nxt = 0, 0
    with open(path, newline="") as f:
        for rec in csv.DictReader(f):
            lauf = int(rec["lauf"])
            nxt = int(rec["seq"]) + 1
    return lauf, nxt


def sammeln(args: argparse.Namespace) -> None:
    lauf, nxt = read_state(args.datei)
    new_file = not os.path.exists(args.datei)
    f = open(args.datei, "a", newline="")
    w = csv.writer(f)
    if new_file:
        w.writerow(["lauf", *FIELDS, "abgeholt"])
    print(f"Sammle von {args.ip}:{args.port} nach {args.datei} (Lauf {lauf}, ab Nr. {nxt}); Strg+C beendet.")
    last_ok = None
    try:
        while True:
            try:
                count, rows = fetch(args.ip, args.port, nxt)
                if 0 <= count < nxt:  # Gerät neu gestartet: Nummern beginnen wieder bei 0
                    lauf += 1
                    nxt = 0
                    print(f"{time.strftime('%H:%M:%S')}  Neustart erkannt, Lauf {lauf}")
                    count, rows = fetch(args.ip, args.port, 0)
                if rows and int(rows[0]["seq"]) > nxt:
                    print(f"{time.strftime('%H:%M:%S')}  Lücke: Nr. {nxt}–{int(rows[0]['seq']) - 1} schon überschrieben")
                now = int(time.time())
                for rec in rows:
                    w.writerow([lauf, *(rec[k] for k in FIELDS), now])
                    nxt = int(rec["seq"]) + 1
                f.flush()
                last_ok = time.time()
                if rows:
                    r = rows[-1]
                    print(f"{time.strftime('%H:%M:%S')}  +{len(rows):3d}  {r['modus']:8s} {r['prozent']:>3s} %  "
                          f"{r['mv']} mV  USB {'an' if r['usb'] == '1' else 'aus'}")
            except (urllib.error.URLError, OSError, ValueError) as e:
                gone = f", seit {int((time.time() - last_ok) / 60)} min" if last_ok else ""
                print(f"{time.strftime('%H:%M:%S')}  nicht erreichbar ({type(e).__name__}{gone}) – Tiefschlaf?")
            time.sleep(args.alle)
    except KeyboardInterrupt:
        print("\nbeendet")
    finally:
        f.close()


# ------------------------------------------------------------------ auswerten


def load(path: str) -> list[dict]:
    rows = []
    with open(path, newline="") as f:
        for rec in csv.DictReader(f):
            rows.append({
                "lauf": int(rec["lauf"]), "t": int(rec["up_s"]), "modus": rec["modus"],
                "hell": int(rec["hell"]), "pct": int(rec["prozent"]), "mv": int(rec["mv"]),
                "usb": rec["usb"] == "1", "musik": rec["musik"] == "1", "unix": int(rec["unix_s"]),
            })
    # doppelte Einträge (mehrfach abgeholt) entfernen, nach Lauf und Zeit ordnen
    seen, out = set(), []
    for r in sorted(rows, key=lambda r: (r["lauf"], r["t"])):
        k = (r["lauf"], r["t"], r["modus"])
        if k not in seen:
            seen.add(k)
            out.append(r)
    return out


def segments(rows: list[dict]) -> list[list[dict]]:
    """Zusammenhängende Abschnitte gleichen Modus ohne USB."""
    segs, cur = [], []
    for r in rows:
        if cur and (r["lauf"] != cur[-1]["lauf"] or r["modus"] != cur[-1]["modus"] or r["usb"]):
            segs.append(cur)
            cur = []
        if not r["usb"] and r["mv"] > 0:
            cur.append(r)
    if cur:
        segs.append(cur)
    return segs


def slope(points: list[tuple[float, float]]) -> float | None:
    """Steigung der Ausgleichsgeraden (y je x)."""
    n = len(points)
    if n < 3:
        return None
    mx = sum(p[0] for p in points) / n
    my = sum(p[1] for p in points) / n
    sxx = sum((p[0] - mx) ** 2 for p in points)
    if sxx == 0:
        return None
    return sum((p[0] - mx) * (p[1] - my) for p in points) / sxx


def auswerten(args: argparse.Namespace) -> None:
    rows = load(args.datei)
    if args.ab_min:  # Einlaufen (voller Akku fällt anfangs schneller) nicht mitzählen
        start = {}
        for r in rows:
            if not r["usb"]:
                start.setdefault(r["lauf"], r["t"])
        rows = [r for r in rows if r["lauf"] in start and r["t"] >= start[r["lauf"]] + args.ab_min * 60]
    if not rows:
        sys.exit("keine Einträge")
    stats = {m: {"s": 0.0, "dpct": 0.0, "soc_h": [], "mv_h": [], "hell": [], "n": 0} for m in MODES}
    for seg in segments(rows):
        dur = seg[-1]["t"] - seg[0]["t"]
        if dur < MIN_SEG_S:
            continue
        st = stats.setdefault(seg[0]["modus"], {"s": 0.0, "dpct": 0.0, "soc_h": [], "mv_h": [], "hell": [], "n": 0})
        st["s"] += dur
        st["n"] += 1
        st["dpct"] += seg[0]["pct"] - seg[-1]["pct"]
        st["hell"] += [r["hell"] for r in seg]
        t0 = seg[0]["t"]
        settled = [r for r in seg if r["t"] - t0 >= SETTLE_S]
        h = (settled[-1]["t"] - settled[0]["t"]) / 3600 if len(settled) > 1 else 0
        k_soc = slope([((r["t"] - t0) / 3600, soc_from_mv(r["mv"])) for r in settled])
        k_mv = slope([((r["t"] - t0) / 3600, r["mv"]) for r in settled])
        if k_soc is not None and h > 0:
            st["soc_h"].append((-k_soc, h))  # gewichtet nach Dauer
            st["mv_h"].append((-k_mv, h))

    def wavg(pairs):
        tot = sum(w for _, w in pairs)
        return sum(v * w for v, w in pairs) / tot if tot else None

    print(f"Datei {args.datei}: {len(rows)} Einträge, Akku {args.mah} mAh")
    print(f"{'Modus':9s} {'Dauer':>7s} {'Abschn.':>7s} {'Hell.':>5s} │ {'%/h':>5s} {'mA':>5s} {'Laufz.':>7s} │"
          f" {'mV/h':>5s} {'%/h':>5s} {'mA':>5s} {'Laufz.':>7s}")
    print(f"{'':9s} {'':>7s} {'':>7s} {'':>5s} │ {'Ladestand des Chips':^19s} │ {'aus der Spannung':^25s}")
    rate = {}
    for m, st in stats.items():
        if not st["s"]:
            continue
        h = st["s"] / 3600
        pct_h = st["dpct"] / h
        soc_h = wavg(st["soc_h"])
        mv_h = wavg(st["mv_h"])
        hell = sum(st["hell"]) / len(st["hell"])
        rate[m] = soc_h if soc_h and soc_h > 0 else pct_h

        def life(r):
            return f"{100 / r:6.1f}h" if r and r > 0 else "     –"

        def ma(r):
            return f"{args.mah * r / 100:5.0f}" if r and r > 0 else "    –"
        print(f"{m:9s} {h:6.2f}h {st['n']:7d} {hell:4.0f}% │ {pct_h:5.1f} {ma(pct_h)} {life(pct_h)} │"
              + (f" {mv_h:5.0f} {soc_h:5.1f} {ma(soc_h)} {life(soc_h)}" if soc_h is not None else "     –"))
    if not rate:
        print(f"keine Abschnitte ohne USB von mindestens {MIN_SEG_S // 60} min")
    print("Laufzeit = von 100 % bis leer, wenn das Gerät nur in diesem Modus liefe.")

    if args.profil:
        plan = {}
        for part in args.profil.split(","):
            k, v = part.split("=")
            plan[k.strip()] = float(v)
        total_h = sum(plan.values())
        missing = [k for k in plan if k not in rate]
        if missing:
            print(f"\nProfil: keine Messung für {', '.join(missing)}")
        else:
            per_day = sum(rate[k] * h for k, h in plan.items()) * 24 / total_h
            print(f"\nProfil ({args.profil}; je {total_h:g} h): {per_day:.0f} % pro Tag"
                  f" → etwa {100 / per_day:.1f} Tage mit einer Ladung")

    if args.svg:
        write_svg(args.svg, rows)
        print(f"\nVerlauf: {args.svg}")


COLORS = {"betrieb": "#e4572e", "gedimmt": "#f3a712", "uhr": "#29a19c", "aus": "#4062bb", "tief": "#6c4f9c"}


def write_svg(path: str, rows: list[dict]) -> None:
    """Spannung und Ladestand über der Zeit, Hintergrund nach Modus gefärbt (ohne Zusatzpakete)."""
    W, H, L, R, T, B = 1000, 420, 60, 60, 20, 40
    pts = [r for r in rows if r["mv"] > 0]
    if not pts:
        return
    # Zeitachse über alle Läufe fortlaufend (Lauf für Lauf aneinander)
    x, off, last = [], 0, None
    for r in pts:
        if last and r["lauf"] != last["lauf"]:
            off = x[-1] + 60
        x.append(off + r["t"] - (pts[0]["t"] if r["lauf"] == pts[0]["lauf"] else 0))
        last = r
    t_max = max(x[-1], 1)
    mv_lo, mv_hi = min(r["mv"] for r in pts) - 20, max(r["mv"] for r in pts) + 20

    def sx(t): return L + (W - L - R) * t / t_max
    def sy_mv(v): return T + (H - T - B) * (mv_hi - v) / (mv_hi - mv_lo)
    def sy_pct(p): return T + (H - T - B) * (100 - p) / 100

    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" font-family="sans-serif" font-size="12">',
           f'<rect width="{W}" height="{H}" fill="#fff"/>']
    for i in range(len(pts) - 1):
        c = "#ccc" if pts[i]["usb"] else COLORS.get(pts[i]["modus"], "#999")
        out.append(f'<rect x="{sx(x[i]):.1f}" y="{T}" width="{max(sx(x[i + 1]) - sx(x[i]), 0.5):.1f}" '
                   f'height="{H - T - B}" fill="{c}" opacity="0.18"/>')
    out.append('<polyline fill="none" stroke="#222" stroke-width="1.5" points="'
               + " ".join(f"{sx(t):.1f},{sy_mv(r['mv']):.1f}" for t, r in zip(x, pts)) + '"/>')
    out.append('<polyline fill="none" stroke="#2a7ae2" stroke-width="1.5" stroke-dasharray="4 3" points="'
               + " ".join(f"{sx(t):.1f},{sy_pct(r['pct']):.1f}" for t, r in zip(x, pts)) + '"/>')
    out.append(f'<text x="{L - 8}" y="{T + 10}" text-anchor="end">{mv_hi} mV</text>')
    out.append(f'<text x="{L - 8}" y="{H - B}" text-anchor="end">{mv_lo} mV</text>')
    out.append(f'<text x="{W - R + 8}" y="{T + 10}" fill="#2a7ae2">100 %</text>')
    out.append(f'<text x="{W - R + 8}" y="{H - B}" fill="#2a7ae2">0 %</text>')
    out.append(f'<text x="{W - R}" y="{H - 12}" text-anchor="end">{t_max / 3600:.1f} h</text>')
    lx = L
    for m, c in [*COLORS.items(), ("USB", "#ccc")]:
        out.append(f'<rect x="{lx}" y="{H - 22}" width="12" height="12" fill="{c}" opacity="0.5"/>'
                   f'<text x="{lx + 16}" y="{H - 12}">{m}</text>')
        lx += 90
    out.append(f'<text x="{lx + 20}" y="{H - 12}">— Spannung   - - Ladestand</text>')
    out.append("</svg>")
    with open(path, "w") as f:
        f.write("\n".join(out))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("sammeln", help="Protokoll vom Gerät abholen")
    s.add_argument("--ip", required=True, help="Adresse des Geräts (steht im Log beim Start)")
    s.add_argument("--port", type=int, default=8099)
    s.add_argument("--datei", default="akku.csv")
    s.add_argument("--alle", type=int, default=60, help="Sekunden zwischen den Abrufen")
    a = sub.add_parser("auswerten", help="Laufzeit je Modus schätzen")
    a.add_argument("datei")
    a.add_argument("--mah", type=float, default=800, help="Kapazität des Akkus")
    a.add_argument("--profil", help="Stunden je Modus, z. B. betrieb=1,uhr=3,aus=20")
    a.add_argument("--svg", help="Verlauf als SVG-Bild schreiben")
    a.add_argument("--ab-min", type=float, default=0, help="erste Minuten nach dem Abziehen des USB auslassen")
    args = ap.parse_args()
    sys.stdout.reconfigure(line_buffering=True)  # Zeilen sofort zeigen, auch in eine Datei umgeleitet
    {"sammeln": sammeln, "auswerten": auswerten}[args.cmd](args)


if __name__ == "__main__":
    main()
