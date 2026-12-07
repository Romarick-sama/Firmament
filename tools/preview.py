#!/usr/bin/env python3
"""
Génère des aperçus d'écran (PNG) avec le cœur C, sans téléphone :

    python3 tools/preview.py                 # → docs/screenshots/*.png
    python3 tools/preview.py --out /tmp/x

Chaque aperçu oriente une « caméra virtuelle » vers un objet à une date donnée, depuis Paris.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "python"))
# shortcut: le CRT Windows ignore les noms IANA ; CET sans heure d'été (toutes les scènes sont en hiver)
os.environ.setdefault("TZ", "Europe/Paris" if hasattr(__import__("time"), "tzset") else "CET-1")
sys.stdout.reconfigure(encoding="utf-8")   # console Windows (cp1252) : « ➤ », « ◎ »

from firmament import Engine  # noqa: E402
from firmament.render import render  # noqa: E402

W, H, DP = 1080, 2340, 2.75
SCENES = [
    # nom, date, cible visée, décalage azimut, décalage hauteur, roulis, objet guidé, champ
    ("orion", "2026-12-15T22:00:00Z", "Orion", 0, 0, 0, None, 80),
    ("guidage_saturne", "2026-12-15T22:00:00Z", "Saturne", 120, -20, 0, "Saturne", 80),
    ("cancer_sous_horizon", "2026-11-28T13:00:00Z", "Cancer", -40, 50, 0, "Cancer", 80),
    ("jour_soleil", "2026-11-28T11:30:00Z", "Soleil", 0, 0, 15, None, 80),
    ("lune", "2026-11-17T17:30:00Z", "Lune", 0, 0, 0, "Lune", 25),
    ("viseur_mars", "2026-12-15T22:00:00Z", "Mars", 0.4, 0.3, 0, None, 60),
    ("viseur_polaris", "2026-12-15T22:00:00Z", "Polaris", 0.3, 0.2, 0, None, 60),
    ("viseur_andromede", "2026-12-15T22:00:00Z", "Galaxie d'Andromède", 0.3, 0.2, 0, None, 50),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "docs", "screenshots"))
    ap.add_argument("--small", action="store_true", help="images réduites (360 px) pour le README")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    e = Engine()
    e.set_location(48.8566, 2.3522, 35)
    for name, iso, aim, daz, dalt, roll, target, fov in SCENES:
        e.update(iso)
        e.set_target(e.find(target) if target else 0)
        e.refresh_guide()
        e.aim_at(aim, daz, dalt, roll)
        for _ in range(40):
            f = e.frame(W, H, DP, fov=fov)
        img = render(f, W, H, DP, card=e.center_text() if name.startswith("viseur") else None)
        if args.small:
            img = img.resize((360, 780))
        path = os.path.join(args.out, f"{name}.png")
        img.save(path, optimize=True)
        print(path, "|", e.guide_text(iso) or e.status_text(iso).replace("\n", " · "))


if __name__ == "__main__":
    main()
