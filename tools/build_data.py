#!/usr/bin/env python3
"""
Génère les données d'étoiles de l'application et valide les figures de constellations.

Python s'occupe ici de tout ce qui est « texte et données » (résolution des désignations,
validation, lettres grecques) ; le cœur C de l'application ne lit que des fichiers simples.

Entrées :
  data-src/bsc5-orig.json       Yale Bright Star Catalogue, 5e édition (domaine public),
                                converti en JSON. Téléchargé automatiquement s'il manque.
  data-src/constellations.json  Figures de constellations (fichier du projet, CC0).
  data-src/star_names.txt       Noms propres d'étoiles (fichier du projet, CC0).

Sorties (app/src/main/assets/, lues par core/src/catalog.c) :
  stars.csv           hr;ra;dec;vmag;b-v;constellation;désignation;spectre;type;parallaxe
  constellations.txt  abbr|latin|français|alias|hr-hr hr-hr …
  names.txt           hr|nom|alias, alias
  facts.txt           clé|type|fait|fait…   (clé : body:Mars, hr:2491, con:Ori)
  messier.txt         n|ra|dec|mag|taille|forme|constellation|nom|alias|type|distance|fait|fait…

Fiches de connaissances : data-src/facts.json (rédigées pour le projet, CC0).
Catalogue de Messier : data-src/messier.json (saisi et rédigé pour le projet, CC0).

Usage : python3 tools/build_data.py
"""
import json
import math
import os
import re
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "data-src")
ASSETS = os.path.join(ROOT, "app", "src", "main", "assets")
BSC_JSON = os.path.join(SRC, "bsc5-orig.json")
BSC_URL = "https://raw.githubusercontent.com/brettonw/YaleBrightStarCatalog/master/bsc5-orig.json"

GREEK = {"Alp", "Bet", "Gam", "Del", "Eps", "Zet", "Eta", "The", "Iot", "Kap", "Lam", "Mu",
         "Nu", "Xi", "Omi", "Pi", "Rho", "Sig", "Tau", "Ups", "Phi", "Chi", "Psi", "Ome"}

# "9Alp CMa", "4Xi 1CMa", "Alp1Cen", "33 Psc", "1Pi 3Ori"
NAME_RE = re.compile(r"^(\d+)?\s*([A-Z][a-z]{1,2})?\s*(\d)?\s*([A-Z][A-Za-z]{2})$")

MAX_SEGMENT_DEG = 30.0

GREEK_SYMBOL = dict(alp="α", bet="β", gam="γ", del_="δ", eps="ε", zet="ζ", eta="η", the="θ",
                    iot="ι", kap="κ", lam="λ", mu="μ", nu="ν", xi="ξ", omi="ο", pi="π", rho="ρ",
                    sig="σ", tau="τ", ups="υ", phi="φ", chi="χ", psi="ψ", ome="ω")
GREEK_SYMBOL["del"] = GREEK_SYMBOL.pop("del_")
SUPERSCRIPT = str.maketrans("0123456789", "⁰¹²³⁴⁵⁶⁷⁸⁹")


def designation(s):
    """« α¹ Cen », « 41 Ari » ou « HR 1234 »."""
    if s["bayer"]:
        base = s["bayer"].rstrip("0123456789")
        sup = s["bayer"][len(base):].translate(SUPERSCRIPT)
        return f"{GREEK_SYMBOL[base]}{sup} {s['con']}"
    if s["flam"]:
        return f"{s['flam']} {s['con']}"
    return f"HR {s['hr']}"


def load_bsc():
    if not os.path.exists(BSC_JSON):
        print(f"Téléchargement de {BSC_URL} ...")
        os.makedirs(SRC, exist_ok=True)
        urllib.request.urlretrieve(BSC_URL, BSC_JSON)
    with open(BSC_JSON, encoding="utf-8") as f:
        return json.load(f)


def parse_name(name):
    """Renvoie (constellation, bayer, flamsteed) à partir du champ Name du BSC5."""
    if not name:
        return None, "", ""
    m = NAME_RE.match(name.strip())
    if not m:
        return None, "", ""
    flam, greek, sup, con = m.groups()
    bayer = ""
    if greek:
        if greek not in GREEK:
            return None, "", ""
        bayer = greek.lower() + (sup or "")
    return con, bayer, flam or ""


COLOR = {"O": "bleue", "B": "bleu-blanc", "A": "blanche", "F": "jaune-blanc", "G": "jaune",
         "K": "orange", "M": "rouge", "C": "carbonée", "S": "rouge", "N": "carbonée", "R": "carbonée"}
SPECTRUM_RE = re.compile(r"^(?:[dgk]|sd)?([OBAFGKMCSNRWD])([0-9.]*)")
LUMINOSITY_RE = re.compile(r"(VI|IV|V|III|II|Iab|Ia0|Ia|Ib|I)")


def spectral(sp_type):
    """« K0IIIbCN-0.5 » → (« K0 III », « Géante orange »)."""
    m = SPECTRUM_RE.match(sp_type or "")
    if not m:
        return "", "Étoile"
    letter, sub = m.groups()
    if letter == "W":
        return sp_type.split()[0], "Étoile Wolf-Rayet"
    if letter == "D":
        return sp_type.split()[0], "Naine blanche"
    lm = LUMINOSITY_RE.search(sp_type[m.end():])
    lum = lm.group(1) if lm else ""
    color = COLOR.get(letter, "")
    short = f"{letter}{sub} {lum}".strip()
    if lum.startswith("I") and lum not in ("II", "III", "IV"):
        kind = f"Supergéante {color}"
    elif lum == "II":
        kind = f"Géante lumineuse {color}"
    elif lum == "III":
        kind = f"Géante {color}"
    elif lum == "IV":
        kind = f"Sous-géante {color}"
    elif lum == "V":
        kind = f"Naine {color}" if letter in "GKM" else f"Étoile {color} de la séquence principale"
    elif lum == "VI":
        kind = f"Sous-naine {color}"
    else:
        kind = f"Étoile {color}"
    return short, kind.strip()


ORIGINS = {
    "P": "Une des 48 constellations de Ptolémée (IIe siècle)",
    "A": "Issue du découpage du Navire Argo de Ptolémée par Lacaille (1756)",
    "L": "Créée par Nicolas-Louis de Lacaille (1756)",
    "H": "Créée par Johannes Hevelius (1687)",
    "K": "Créée par Keyser et de Houtman (1597), publiée par Bayer (1603)",
    "PL": "Créée par Petrus Plancius (1613)",
    "PL1592": "Créée par Petrus Plancius (1592)",
    "VOPEL": "Introduite par Caspar Vopel (1536), d'après une figure antique",
    "CRUX": "Distinguée du Centaure par les navigateurs européens au XVIe siècle",
}
SKY_AREA = 41253   # degrés carrés


def build_facts(facts, stars_by_ref, errors):
    """Lignes de facts.txt : clé|type|fait|fait…"""
    out = []
    for body, f in facts["bodies"].items():
        out.append("|".join([f"body:{body}", f["type"]] + f["facts"]))
    for ref, lines in facts["stars"].items():
        s = stars_by_ref(ref)
        if s is None:
            errors.append(f"facts.json : étoile introuvable « {ref} »")
            continue
        out.append("|".join([f"hr:{s['hr']}", ""] + lines))
    cons = {k: v for k, v in facts["constellations"].items() if not k.startswith("_")}
    total = sum(c["area"] for c in cons.values())
    if abs(total - SKY_AREA) > 3:
        errors.append(f"facts.json : superficie totale {total} au lieu de {SKY_AREA} degrés carrés")
    ptolemy = sum(1 for c in cons.values() if c["origin"] == "P") + 1   # + le Navire Argo
    if len(cons) != 88 or ptolemy != 48:
        errors.append(f"facts.json : {len(cons)} constellations, {ptolemy} de Ptolémée")
    rank = {k: i + 1 for i, k in enumerate(sorted(cons, key=lambda k: -cons[k]["area"]))}
    for abbr, c in cons.items():
        kind = "Constellation du zodiaque" if c.get("zodiac") else "Constellation"
        lines = [ORIGINS[c["origin"]],
                 f"Superficie : {c['area']} degrés carrés ({rank[abbr]}e sur 88)"] + c.get("facts", [])
        out.append("|".join([f"con:{abbr}", kind] + lines))
    for line in out:
        if "\n" in line:
            errors.append(f"facts.json : retour à la ligne interdit ({line[:40]})")
    return out


def build_stars(bsc):
    stars = []
    for s in bsc:
        if "RAh" not in s or "Vmag" not in s:
            continue  # quelques objets non stellaires retirés du catalogue
        ra = (int(s["RAh"]) + int(s["RAm"]) / 60 + float(s["RAs"]) / 3600) * 15
        dec = int(s["DEd"]) + int(s["DEm"]) / 60 + int(s["DEs"]) / 3600
        if s.get("DE-") == "-":
            dec = -dec
        con, bayer, flam = parse_name(s.get("Name"))
        bv = s.get("B-V", "").strip()
        plx = s.get("Parallax", "").strip()
        sp, stype = spectral(s.get("SpType", ""))
        stars.append({
            "hr": int(s["HR"]), "ra": ra, "dec": dec, "mag": float(s["Vmag"]),
            "bv": float(bv) if bv else 0.6, "con": con or "", "bayer": bayer, "flam": flam,
            "sp": sp, "type": stype, "plx": float(plx) if plx else 0.0,
        })
    return stars


class Resolver:
    """Même règle de résolution que l'app (data/SkyCatalog.kt)."""

    def __init__(self, stars):
        self.by_hr = {s["hr"]: s for s in stars}
        self.index = {}
        for s in stars:
            if not s["con"]:
                continue
            keys = []
            if s["bayer"]:
                keys.append(s["bayer"])
                base = s["bayer"].rstrip("0123456789")
                if base != s["bayer"]:
                    keys.append(base)
            if s["flam"]:
                keys.append(s["flam"])
            for k in keys:
                self.index.setdefault((s["con"], k), []).append(s)

    def resolve(self, ref, default_con):
        if ref.startswith("HR"):
            return self.by_hr.get(int(ref[2:]))
        con, key = (ref.split(":", 1) if ":" in ref else (default_con, ref))
        cands = self.index.get((con, key))
        if not cands:
            return None
        return min(cands, key=lambda s: s["mag"])


MESSIER_SHAPES = {"G", "GC", "OC", "NB", "PN"}


def build_messier(objs, abbrs, errors):
    """Lignes de messier.txt, avec validation du catalogue."""
    out = []
    if sorted(o["m"] for o in objs) != list(range(1, 111)):
        errors.append("messier.json : il faut M1 à M110, chacun une fois")
    for o in objs:
        tag = f"messier.json M{o['m']}"
        h, mm = o["ra"].split()
        ra = (int(h) + float(mm) / 60) * 15
        sign = -1 if o["dec"].startswith("-") else 1
        d, dm = o["dec"].lstrip("+-").split()
        dec = sign * (int(d) + float(dm) / 60)
        if not (0 <= ra < 360 and -90 <= dec <= 90):
            errors.append(f"{tag} : position invalide")
        if o["shape"] not in MESSIER_SHAPES:
            errors.append(f"{tag} : forme « {o['shape']} » inconnue")
        if o["con"] not in abbrs:
            errors.append(f"{tag} : constellation « {o['con']} » inconnue")
        aliases = [f"M{o['m']}", o["ngc"]] + [a.strip() for a in o.get("en", "").split(",") if a.strip()]
        aliases.append(f"M {o['m']}")       # recherche « M 31 »
        name = o.get("fr") or aliases.pop(0)
        fields = [str(o["m"]), f"{ra:.4f}", f"{dec:.4f}", f"{o['mag']:.1f}", f"{o['size']:g}", o["shape"],
                  o["con"], name, ", ".join(aliases), o["type"], str(o["dist"])] + o.get("facts", [])
        if any("|" in x or "\n" in x for x in fields):
            errors.append(f"{tag} : « | » ou retour à la ligne interdit")
        out.append("|".join(fields))
    return out


def unit(ra, dec):
    a, d = math.radians(ra), math.radians(dec)
    return (math.cos(d) * math.cos(a), math.cos(d) * math.sin(a), math.sin(d))


def sep_deg(s1, s2):
    u, v = unit(s1["ra"], s1["dec"]), unit(s2["ra"], s2["dec"])
    dot = max(-1.0, min(1.0, sum(a * b for a, b in zip(u, v))))
    return math.degrees(math.acos(dot))


def main():
    stars = build_stars(load_bsc())
    stars.sort(key=lambda s: s["hr"])
    with open(os.path.join(ASSETS, "stars.csv"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Yale Bright Star Catalogue 5e éd. (domaine public)\n"
                "# hr;ra;dec;vmag;bv;con;désignation;spectre;type;parallaxe\n")
        for s in stars:
            f.write(f"{s['hr']};{s['ra']:.5f};{s['dec']:.5f};{s['mag']:.2f};{s['bv']:.2f};"
                    f"{s['con']};{designation(s)};{s['sp']};{s['type']};{s['plx']:.3f}\n")
    print(f"stars.csv : {len(stars)} étoiles")

    res = Resolver(stars)
    errors, warnings = [], []

    with open(os.path.join(SRC, "constellations.json"), encoding="utf-8") as f:
        cons = json.load(f)["constellations"]
    con_lines = []
    abbrs = [c["abbr"] for c in cons]
    if len(set(abbrs)) != 88:
        errors.append(f"{len(set(abbrs))} constellations distinctes au lieu de 88")
    for c in cons:
        segments = []
        for line in c["lines"]:
            prev = None
            for ref in line:
                s = res.resolve(ref, c["abbr"])
                if s is None:
                    errors.append(f"{c['abbr']}: étoile introuvable « {ref} »")
                    prev = None
                    continue
                if prev is not None:
                    d = sep_deg(prev[1], s)
                    if d > MAX_SEGMENT_DEG:
                        warnings.append(f"{c['abbr']}: segment {prev[0]}-{ref} long de {d:.1f}°")
                    segments.append(f"{prev[1]['hr']}-{s['hr']}")
                prev = (ref, s)
        for field in ("latin", "fr"):
            if "|" in c[field]:
                errors.append(f"{c['abbr']}: caractère « | » interdit")
        con_lines.append("|".join([c["abbr"], c["latin"], c["fr"], ", ".join(c.get("aliases", [])),
                                   " ".join(segments)]))
    with open(os.path.join(ASSETS, "constellations.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Figures de constellations du projet Firmament (CC0) - générées depuis "
                "data-src/constellations.json\n# abbr|latin|français|alias|segments hr-hr\n")
        f.write("\n".join(con_lines) + "\n")

    names = []
    with open(os.path.join(SRC, "star_names.txt"), encoding="utf-8") as f:
        for raw in f:
            raw = raw.strip()
            if not raw or raw.startswith("#"):
                continue
            ref, name, aliases = (p.strip() for p in raw.split("|"))
            s = res.resolve(ref.split(":", 1)[1], ref.split(":", 1)[0])
            if s is None:
                errors.append(f"star_names: étoile introuvable « {ref} » ({name})")
                continue
            names.append({"ref": ref, "hr": s["hr"], "name": name,
                          "aliases": [a.strip() for a in aliases.split(",") if a.strip()]})
    with open(os.path.join(ASSETS, "names.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Noms propres d'étoiles (CC0) - générés depuis data-src/star_names.txt\n# hr|nom|alias\n")
        for n in names:
            f.write(f"{n['hr']}|{n['name']}|{', '.join(n['aliases'])}\n")
    print(f"names.txt : {len(names)} noms, constellations.txt : {len(con_lines)} constellations")

    with open(os.path.join(SRC, "facts.json"), encoding="utf-8") as f:
        facts = json.load(f)

    def by_ref(ref):
        con, key = ref.split(":", 1)
        return res.resolve(key, con)

    fact_lines = build_facts(facts, by_ref, errors)
    with open(os.path.join(ASSETS, "facts.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Fiches de connaissances (CC0) - générées depuis data-src/facts.json\n# clé|type|faits…\n")
        f.write("\n".join(fact_lines) + "\n")
    print(f"facts.txt : {len(fact_lines)} fiches")

    with open(os.path.join(SRC, "messier.json"), encoding="utf-8") as f:
        messier = json.load(f)["objects"]
    messier_lines = build_messier(messier, set(abbrs), errors)
    with open(os.path.join(ASSETS, "messier.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Catalogue de Messier (CC0) - généré depuis data-src/messier.json\n"
                "# n|ra|dec|mag|taille|forme|constellation|nom|alias|type|distance|faits…\n")
        f.write("\n".join(messier_lines) + "\n")
    print(f"messier.txt : {len(messier_lines)} objets")

    import outlines     # tools/outlines.py : projection et lissage des contours
    with open(os.path.join(SRC, "outlines.json"), encoding="utf-8") as f:
        drawn = {k: v for k, v in json.load(f).items() if not k.startswith("_")}
    outline_lines = []
    for abbr, entry in drawn.items():
        if abbr not in abbrs:
            errors.append(f"outlines.json : constellation « {abbr} » inconnue")
            continue
        paths = outlines.sky_paths(entry)
        outline_lines.append("|".join([abbr] + [" ".join(f"{ra:.3f},{dec:.3f}" for ra, dec in p) for p in paths]))
    missing = [a for a in abbrs if a not in drawn]
    if missing:
        errors.append(f"outlines.json : {len(missing)} constellations sans contour ({' '.join(missing)})")
    with open(os.path.join(ASSETS, "outlines.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Contours dessinés des constellations (CC0) - générés depuis data-src/outlines.json\n"
                "# abbr|ad,déc ad,déc …|… (un tracé par champ, degrés J2000)\n")
        f.write("\n".join(outline_lines) + "\n")
    print(f"outlines.txt : {len(outline_lines)} contours")

    for w in warnings:
        print("AVERTISSEMENT", w)
    for e in errors:
        print("ERREUR", e)
    if errors:
        sys.exit(1)
    print("Toutes les figures de constellations sont valides.")


if __name__ == "__main__":
    main()
