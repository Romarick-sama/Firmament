#!/usr/bin/env python3
"""
Contours dessinés des constellations (data-src/outlines.json, CC0) : outil de dessin et d'aperçu.

    python tools/outlines.py chart Leo Ori       # cartes de travail quadrillées → build/outlines/Leo-chart.png
    python tools/outlines.py render Leo          # aperçu final → build/outlines/Leo.png
    python tools/outlines.py montage Leo Ori Sco Cnc planche.png   # aperçus 2 × 2
    python tools/outlines.py merge nouveaux.json # ajoute des contours {"Abbr": [tracés…]}

Chaque constellation est dessinée sur une carte en projection gnomonique centrée sur sa figure
(nord en haut, est à gauche, comme vu depuis le sol), de 1000 × 1000 points. Les contours sont
des listes de points de cette carte ; le centre et l'échelle de la projection sont enregistrés
avec eux, pour que les points restent valables. Les tracés sont lissés (Catmull-Rom).
"""
import json
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "app", "src", "main", "assets")
OUTLINES = os.path.join(ROOT, "data-src", "outlines.json")
OUT = os.path.join(ROOT, "build", "outlines")
SIZE = 1000


def load_stars():
    stars = {}
    for line in open(os.path.join(ASSETS, "stars.csv"), encoding="utf-8"):
        if line.startswith("#"):
            continue
        f = line.rstrip("\n").split(";")
        stars[int(f[0])] = dict(ra=float(f[1]), dec=float(f[2]), mag=float(f[3]), con=f[5], desig=f[6])
    return stars


def load_figure(abbr):
    for line in open(os.path.join(ASSETS, "constellations.txt"), encoding="utf-8"):
        f = line.rstrip("\n").split("|")
        if f[0] == abbr:
            return f[2], [tuple(map(int, s.split("-"))) for s in f[4].split()]
    raise SystemExit(f"constellation inconnue : {abbr}")


def unit(ra, dec):
    r, d = math.radians(ra), math.radians(dec)
    return (math.cos(d) * math.cos(r), math.cos(d) * math.sin(r), math.sin(d))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


class Projection:
    def __init__(self, ra, dec, scale):
        self.ra, self.dec, self.scale = ra, dec, scale       # scale : points par unité de plan tangent
        r, d = math.radians(ra), math.radians(dec)
        self.c = unit(ra, dec)
        self.e = (-math.sin(r), math.cos(r), 0.0)
        self.n = (-math.sin(d) * math.cos(r), -math.sin(d) * math.sin(r), math.cos(d))

    def to_xy(self, ra, dec):
        v = unit(ra, dec)
        z = dot(v, self.c)
        if z <= 0.05:
            return None
        return SIZE / 2 - dot(v, self.e) / z * self.scale, SIZE / 2 - dot(v, self.n) / z * self.scale

    def to_radec(self, x, y):
        tx, ty = (SIZE / 2 - x) / self.scale, (SIZE / 2 - y) / self.scale
        v = [self.c[i] + tx * self.e[i] + ty * self.n[i] for i in range(3)]
        norm = math.sqrt(dot(v, v))
        v = [a / norm for a in v]
        return math.degrees(math.atan2(v[1], v[0])) % 360, math.degrees(math.asin(v[2]))


def auto_projection(stars, segs):
    hrs = {h for s in segs for h in s}
    v = [sum(unit(stars[h]["ra"], stars[h]["dec"])[i] for h in hrs) for i in range(3)]
    norm = math.sqrt(dot(v, v))
    ra = math.degrees(math.atan2(v[1], v[0])) % 360
    dec = math.degrees(math.asin(v[2] / norm))
    p = Projection(ra, dec, 1.0)
    extent = max(max(abs(a - SIZE / 2) for a in p.to_xy(stars[h]["ra"], stars[h]["dec"])) for h in hrs)
    return Projection(ra, dec, (SIZE * 0.36) / extent)


def smooth(points, closed, steps=8):
    """Courbe de Catmull-Rom passant par les points."""
    pts = [tuple(p) for p in points]
    if len(pts) < 3:
        return pts
    ext = ([pts[-1]] + pts + pts[:2]) if closed else ([pts[0]] + pts + [pts[-1]])
    out = []
    for i in range(1, len(ext) - 2):
        p0, p1, p2, p3 = ext[i - 1], ext[i], ext[i + 1], ext[i + 2]
        for s in range(steps):
            t = s / steps
            t2, t3 = t * t, t * t * t
            out.append(tuple(0.5 * (2 * p1[k] + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2
                                    + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3) for k in range(2)))
    out.append(pts[0] if closed else pts[-1])
    return out


def straight(points, closed, steps=8):
    """Polygone à angles vifs, subdivisé pour suivre la courbure du ciel."""
    pts = [tuple(p) for p in points] + ([tuple(points[0])] if closed else [])
    out = [a for a, b in zip(pts, pts[1:]) for a in
           [(a[0] + (b[0] - a[0]) * s / steps, a[1] + (b[1] - a[1]) * s / steps) for s in range(steps)]]
    return out + [pts[-1]]


def path_points(path, steps=8):
    """Points d'un tracé : lissé, ou droit si "straight" (règles, cadres, triangles)."""
    f = straight if path.get("straight") else smooth
    return f(path["points"], path.get("closed", False), steps)


def sky_paths(entry, steps=4):
    """Tracés d'une constellation, en (ad, déc) degrés : ce que lit l'application."""
    proj = Projection(*entry["center"], entry["scale"])
    return [[proj.to_radec(x, y) for x, y in path_points(p, steps)] for p in entry["paths"]]


def font(size):
    for f in ("DejaVuSans.ttf", "arial.ttf", "C:/Windows/Fonts/arial.ttf"):
        try:
            return ImageFont.truetype(f, size)
        except OSError:
            pass
    return ImageFont.load_default()


def draw(abbr, mode, quiet=False):
    stars = load_stars()
    name, segs = load_figure(abbr)
    data = json.load(open(OUTLINES, encoding="utf-8")) if os.path.exists(OUTLINES) else {}
    entry = data.get(abbr)
    proj = Projection(*entry["center"], entry["scale"]) if entry else auto_projection(stars, segs)
    chart = mode == "chart"

    img = Image.new("RGB", (SIZE, SIZE), (14, 22, 40) if chart else (3, 33, 79))
    d = ImageDraw.Draw(img, "RGBA")
    if chart:
        small = font(14)
        for k in range(0, SIZE + 1, 50):
            col = (60, 80, 110) if k % 100 else (90, 115, 150)
            d.line((k, 0, k, SIZE), fill=col)
            d.line((0, k, SIZE, k), fill=col)
            if k % 100 == 0:
                d.text((k + 2, 2), str(k), font=small, fill=(150, 170, 200))
                d.text((2, k + 2), str(k), font=small, fill=(150, 170, 200))

    # contours (sous les étoiles)
    for path in (entry or {}).get("paths", []):
        pts = path_points(path)
        d.line(pts, fill=(176, 190, 214, 235), width=5, joint="curve")
        if chart:
            for i, (x, y) in enumerate(path["points"]):
                d.ellipse((x - 3, y - 3, x + 3, y + 3), fill=(255, 120, 120))
                d.text((x + 4, y - 14), str(i), font=font(11), fill=(255, 150, 150))

    # figure
    for a, b in segs:
        pa = proj.to_xy(stars[a]["ra"], stars[a]["dec"])
        pb = proj.to_xy(stars[b]["ra"], stars[b]["dec"])
        if pa and pb:
            d.line((pa, pb), fill=(214, 110, 60, 255), width=3)

    # étoiles
    fig = {h for s in segs for h in s}
    for hr, s in stars.items():
        if s["mag"] > 6.0:
            continue
        p = proj.to_xy(s["ra"], s["dec"])
        if not p or not (-10 < p[0] < SIZE + 10 and -10 < p[1] < SIZE + 10):
            continue
        r = max(1.2, 6.5 - s["mag"] * 1.0)
        if hr in fig:
            d.ellipse((p[0] - r - 2.5, p[1] - r - 2.5, p[0] + r + 2.5, p[1] + r + 2.5), fill=(60, 90, 150, 200))
        d.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=(255, 255, 255))
        if chart and hr in fig:
            d.text((p[0] + r + 3, p[1] - 6), s["desig"], font=font(13), fill=(255, 220, 140))
    if not chart:
        d.text((24, SIZE - 46), name.upper(), font=font(26), fill=(176, 190, 214))
    os.makedirs(OUT, exist_ok=True)
    out = os.path.join(OUT, f"{abbr}-chart.png" if chart else f"{abbr}.png")
    if chart:
        img = img.resize((700, 700))     # carte de travail : graduations en points de la carte 1000 × 1000
    img.save(out)
    if not quiet:
        print(out)


def save(data):
    """Écrit outlines.json avec un tracé par ligne (lisible et facile à retoucher)."""
    out = ["{"]
    items = list(data.items())
    for k, (abbr, e) in enumerate(items):
        comma = "," if k < len(items) - 1 else ""
        if abbr.startswith("_"):
            out.append(f"  {json.dumps(abbr)}: {json.dumps(e, ensure_ascii=False)}{comma}")
            continue
        out.append(f'  "{abbr}": {{"center": {json.dumps(e["center"])}, "scale": {e["scale"]}, "paths": [')
        out.append(",\n".join("    " + json.dumps(p, ensure_ascii=False) for p in e["paths"]))
        out.append("  ]}" + comma)
    out.append("}")
    with open(OUTLINES, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")


def merge(path):
    """Ajoute ou remplace des contours : {"Abbr": [tracés…]} ; centre et échelle automatiques."""
    data = json.load(open(OUTLINES, encoding="utf-8"))
    stars = load_stars()
    for abbr, paths in json.load(open(path, encoding="utf-8")).items():
        if abbr not in data:
            p = auto_projection(stars, load_figure(abbr)[1])
            data[abbr] = {"center": [round(p.ra, 4), round(p.dec, 4)], "scale": round(p.scale, 2)}
        data[abbr]["paths"] = paths
    save(data)


def montage(abbrs, out, mode="render"):
    """Planche 2 × 2 (ou plus) des aperçus ou des cartes de travail, en 500 × 500."""
    for a in abbrs:
        draw(a, mode, quiet=True)
    cols = 2
    rows = (len(abbrs) + 1) // 2
    sheet = Image.new("RGB", (500 * cols, 500 * rows))
    name = "{}-chart.png" if mode == "chart" else "{}.png"
    for i, a in enumerate(abbrs):
        sheet.paste(Image.open(os.path.join(OUT, name.format(a))).resize((500, 500)), (500 * (i % cols), 500 * (i // cols)))
    sheet.save(out)
    print(out)


if __name__ == "__main__":
    cmd, args = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 2 else (None, [])
    if cmd in ("chart", "render"):
        for a in args:
            draw(a, cmd)
    elif cmd == "merge":
        merge(args[0])
    elif cmd == "montage":
        montage(args[:-1], args[-1])
    elif cmd == "charts":
        montage(args[:-1], args[-1], "chart")
    else:
        raise SystemExit(__doc__)
