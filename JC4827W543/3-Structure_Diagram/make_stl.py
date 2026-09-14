# -*- coding: utf-8 -*-
"""
JC4827W543  ->  PCB kart govdesi STL

Kaynak : 3-Structure_Diagram/JC4827W543-V1.0结构.dwg
         (Altium DXF export; MECHANICAL_1 / KEEP-OUT_LAYER / PAD_HOLES katmanlari)
Birim  : mm.  Z=0 kartin alt yuzeyi, Z=PCB_T ust yuzeyi.
Kullanim: python make_stl.py [kalinlik_mm] [cikti.stl]
"""
import math
import struct
import sys

import numpy as np
import mapbox_earcut as earcut

# ----------------------------------------------------------------- parametreler
PCB_T = float(sys.argv[1]) if len(sys.argv) > 1 else 1.6   # PCB kalinligi (standart FR4)
OUT = sys.argv[2] if len(sys.argv) > 2 else "JC4827W543_PCB.stl"
TOL = 0.005            # yay duzlestirme sapma toleransi (mm)

# --- kart dis olculeri (spec: 120 x 70.2 mm) ---
X0, X1 = 0.0, 120.0
Y0, Y1 = 0.0, 70.2
EAR_R = 4.0                    # kose kulakcigi yaricapi (yarim daire)
EAR_CX = (4.0, 116.0)          # kulakcik merkezi X (sol, sag)
EAR_CY = (4.0, 66.2)           # kulakcik merkezi Y (alt, ust)
BODY_XL = 7.0                  # ana govde sol kenari
BODY_XR = 113.0                # ana govde sag kenari
Y_EAR_B = EAR_CY[0] + EAR_R    # 8.0  - alt kulakciklarin ust teget hatti
Y_EAR_T = EAR_CY[1] - EAR_R    # 62.2 - ust kulakciklarin alt teget hatti

# --- alt kenardaki centik (karttan cikarilmis bosluk) ---
N_XL, N_XR = 12.30, 30.10      # centigin yan duvarlari
N_Y = 2.55                     # centik derinligi
N_RO = 0.25                    # y=0 kosesindeki disbukey radius
N_RI = 0.50                    # centik ust kosesindeki icbukey radius

# --- ic yarik (LCD FPC gecisi), yuvarlatilmis dikdortgen ---
SLOT = (70.87, 21.63, 93.51, 24.59)   # xmin, ymin, xmax, ymax
SLOT_R = 0.50

# --- vida delikleri: PAD_HOLES katmanindaki 4 adet r=1.6 delik (M3 gecme) ---
SCREW_R = 1.6
SCREWS = [(3.5, 4.0), (116.1, 4.0), (3.5, 66.1), (116.1, 66.1)]

PI = math.pi


# ----------------------------------------------------------------- yardimcilar
def nseg(r, a0, a1):
    """TOL sapmasini saglayacak segment sayisi"""
    if r <= 0:
        return 1
    step = 2 * math.acos(max(-1.0, min(1.0, 1 - TOL / r)))
    return max(2, int(math.ceil(abs(a1 - a0) / max(step, 1e-6))))


def arc(out, cx, cy, r, a0, a1, skip_first=True):
    """a0 -> a1 yayini out listesine ekle (radyan; isaret donme yonunu verir)"""
    n = nseg(r, a0, a1)
    start = 1 if (skip_first and out) else 0
    for i in range(start, n + 1):
        a = a0 + (a1 - a0) * i / n
        out.append((cx + r * math.cos(a), cy + r * math.sin(a)))


def circle(cx, cy, r, ccw=True):
    n = nseg(r, 0.0, 2 * PI)
    pts = []
    for i in range(n):
        a = 2 * PI * i / n
        if not ccw:
            a = -a
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def rrect(xmin, ymin, xmax, ymax, r, ccw=True):
    """yuvarlatilmis dikdortgen halkasi"""
    o = []
    arc(o, xmax - r, ymin + r, r, -PI / 2, 0.0, skip_first=False)
    arc(o, xmax - r, ymax - r, r, 0.0, PI / 2)
    arc(o, xmin + r, ymax - r, r, PI / 2, PI)
    arc(o, xmin + r, ymin + r, r, PI, 3 * PI / 2)
    if not ccw:
        o.reverse()
    return o


def clean_ring(ring, eps=1e-7):
    """ust uste binen ardisik noktalari ve kapanis tekrarini at"""
    out = []
    for p in ring:
        if not out or math.dist(p, out[-1]) > eps:
            out.append(p)
    while len(out) > 3 and math.dist(out[0], out[-1]) <= eps:
        out.pop()
    return out


def signed_area(ring):
    a = 0.0
    n = len(ring)
    for i in range(n):
        x0, y0 = ring[i]
        x1, y1 = ring[(i + 1) % n]
        a += x0 * y1 - x1 * y0
    return a / 2


def point_in_ring(pt, ring):
    x, y = pt
    inside = False
    n = len(ring)
    for i in range(n):
        x0, y0 = ring[i]
        x1, y1 = ring[(i + 1) % n]
        if (y0 > y) != (y1 > y):
            xin = (x1 - x0) * (y - y0) / (y1 - y0) + x0
            if x < xin:
                inside = not inside
    return inside


# ----------------------------------------------------------------- dis hat (CCW)
o = []
# 1) alt kenar: sol kulakciktan centige kadar
o.append((EAR_CX[0], Y0))
o.append((N_XL - N_RO, Y0))
arc(o, N_XL - N_RO, Y0 + N_RO, N_RO, -PI / 2, 0.0)        # disbukey kose (CCW)
o.append((N_XL, N_Y - N_RI))
arc(o, N_XL + N_RI, N_Y - N_RI, N_RI, PI, PI / 2)         # icbukey kose (CW)
o.append((N_XR - N_RI, N_Y))
arc(o, N_XR - N_RI, N_Y - N_RI, N_RI, PI / 2, 0.0)        # icbukey kose (CW)
o.append((N_XR, Y0 + N_RO))
arc(o, N_XR + N_RO, Y0 + N_RO, N_RO, PI, 3 * PI / 2)      # disbukey kose (CCW)
o.append((EAR_CX[1], Y0))
# 2) sag-alt kulakcik (yarim daire)
arc(o, EAR_CX[1], EAR_CY[0], EAR_R, -PI / 2, PI / 2)
# 3) sag govde kenari
o.append((BODY_XR, Y_EAR_B))
o.append((BODY_XR, Y_EAR_T))
o.append((EAR_CX[1], Y_EAR_T))
# 4) sag-ust kulakcik
arc(o, EAR_CX[1], EAR_CY[1], EAR_R, -PI / 2, PI / 2)
# 5) ust kenar
o.append((EAR_CX[0], Y1))
# 6) sol-ust kulakcik
arc(o, EAR_CX[0], EAR_CY[1], EAR_R, PI / 2, 3 * PI / 2)
# 7) sol govde kenari
o.append((BODY_XL, Y_EAR_T))
o.append((BODY_XL, Y_EAR_B))
o.append((EAR_CX[0], Y_EAR_B))
# 8) sol-alt kulakcik -> baslangica kapanir
arc(o, EAR_CX[0], EAR_CY[0], EAR_R, PI / 2, 3 * PI / 2)

outer = clean_ring(o)
if signed_area(outer) < 0:
    outer.reverse()

# ----------------------------------------------------------------- delikler (CW)
holes = [("ic yarik (LCD FPC gecisi)", rrect(*SLOT, SLOT_R, ccw=False))]
for i, (cx, cy) in enumerate(SCREWS, 1):
    holes.append((f"vida deligi #{i} @ ({cx}, {cy}) cap {2 * SCREW_R}", circle(cx, cy, SCREW_R, ccw=False)))

holes = [(name, clean_ring(h)) for name, h in holes]
for name, h in holes:
    if signed_area(h) > 0:
        h.reverse()
    c = (sum(p[0] for p in h) / len(h), sum(p[1] for p in h) / len(h))
    assert point_in_ring(c, outer), f"{name} kart disinda kaldi"

# ----------------------------------------------------------------- ucgenleme
rings = [outer] + [h for _, h in holes]
verts, ends = [], []
for r in rings:
    verts.extend(r)
    ends.append(len(verts))
V = np.array(verts, dtype=np.float64)
idx = earcut.triangulate_float64(V, np.array(ends, dtype=np.uint32)).reshape(-1, 3)

# ----------------------------------------------------------------- mesh
tris = []
for t in idx:                                     # ust yuzey (+Z)
    tris.append(tuple((V[i][0], V[i][1], PCB_T) for i in t))
for t in idx:                                     # alt yuzey (-Z)
    p = [(V[i][0], V[i][1], 0.0) for i in t]
    tris.append((p[0], p[2], p[1]))
for r in rings:                                   # yan duvarlar
    n = len(r)
    for i in range(n):
        x0, y0 = r[i]
        x1, y1 = r[(i + 1) % n]
        a = (x0, y0, 0.0)
        b = (x1, y1, 0.0)
        c = (x1, y1, PCB_T)
        d = (x0, y0, PCB_T)
        tris.append((a, b, c))
        tris.append((a, c, d))


# ----------------------------------------------------------------- STL yaz
def normal(a, b, c):
    u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
    v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    L = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2) or 1.0
    return (n[0] / L, n[1] / L, n[2] / L)


header = f"JC4827W543 PCB t={PCB_T}mm - from JC4827W543-V1.0.dwg"
with open(OUT, "wb") as f:
    f.write(header.ljust(80)[:80].encode("ascii", "replace"))
    f.write(struct.pack("<I", len(tris)))
    for a, b, c in tris:
        f.write(struct.pack("<12fH", *normal(a, b, c), *a, *b, *c, 0))

# ----------------------------------------------------------------- dogrulama
edges = {}
for a, b, c in tris:
    for e in ((a, b), (b, c), (c, a)):
        k = tuple(sorted((tuple(round(v, 6) for v in e[0]), tuple(round(v, 6) for v in e[1]))))
        edges[k] = edges.get(k, 0) + 1
bad = sum(1 for v in edges.values() if v != 2)

vol = 0.0
for a, b, c in tris:
    vol += (a[0] * (b[1] * c[2] - c[1] * b[2])
            - a[1] * (b[0] * c[2] - c[0] * b[2])
            + a[2] * (b[0] * c[1] - c[0] * b[1])) / 6

xs = [p[0] for p in outer]
ys = [p[1] for p in outer]
plate = (max(xs) - min(xs)) * (max(ys) - min(ys)) * PCB_T
print(f"cikti         : {OUT}")
print(f"ucgen sayisi  : {len(tris)}")
print(f"dis hat       : {len(outer)} nokta, {len(holes)} delik/bosluk")
print(f"bbox          : X {min(xs):.3f}..{max(xs):.3f} ({max(xs) - min(xs):.2f} mm) | "
      f"Y {min(ys):.3f}..{max(ys):.3f} ({max(ys) - min(ys):.2f} mm) | Z 0..{PCB_T}")
print(f"hacim         : {vol:.1f} mm3  (dolu plaka {plate:.1f} mm3, oran {100 * vol / plate:.1f}%)")
print(f"su gecirmez   : {'EVET' if bad == 0 else 'HAYIR - ' + str(bad) + ' hatali kenar'}")
print("bosluklar     :")
for name, h in holes:
    print(f"   - {name}  [{len(h)} nokta]")
