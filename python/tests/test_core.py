"""
Tests du cœur C (via ctypes), comparés au paquet Python officiel « astronomy-engine »,
utilisé comme référence indépendante.

    pip install -r python/requirements.txt
    cmake -S core -B core/build && cmake --build core/build
    pytest python/tests
"""
import math
import os
import time

import astronomy
import pytest

from firmament import (OP_ARROW, OP_END, OP_GROUND, OP_LINES, OP_MOON, OP_PLANET, OP_STARS, OP_TARGET,
                       OP_TEXT, Engine, to_ms)

if hasattr(time, "tzset"):
    os.environ["TZ"] = "Europe/Paris"
    time.tzset()
else:
    # shortcut: le CRT Windows ne connaît pas les noms IANA ; CET sans heure d'été suffit,
    # les heures locales testées sont toutes en hiver.
    os.environ["TZ"] = "CET-1"

PARIS = (48.8566, 2.3522, 35.0)
W, H, DP = 1080, 2340, 2.75


@pytest.fixture(scope="module")
def eng():
    e = Engine()
    e.set_location(*PARIS)
    return e


def ref_time(iso):
    return astronomy.Time((to_ms(iso) - 946728000000.0) / 86400000.0)


def ref_star(e, name, iso, lat, lon, alt_m):
    """Azimut / hauteur d'après astronomy-engine (Python), avec les coordonnées du catalogue."""
    hr = next(l for l in e.info(e.find(name)) if "HR " in l).split("HR ")[1]
    line = next(l for l in open(os.path.join(os.path.dirname(__file__), "../../app/src/main/assets/stars.csv"),
                                encoding="utf-8") if l.startswith(hr + ";"))
    _, ra, dec, *_ = line.split(";")
    astronomy.DefineStar(astronomy.Body.Star1, float(ra) / 15.0, float(dec), 1000)
    t, obs = ref_time(iso), astronomy.Observer(lat, lon, alt_m)
    eq = astronomy.Equator(astronomy.Body.Star1, t, obs, True, True)
    h = astronomy.Horizon(t, obs, eq.ra, eq.dec, astronomy.Refraction.Normal)
    return h.azimuth, h.altitude


def ops_of(frame, op):
    """Extrait les commandes d'un type donné (décodage du flux)."""
    sizes = {1: lambda o, i: 1, 2: lambda o, i: 3 + 2 * int(o[i + 2]), 3: lambda o, i: 4,
             4: lambda o, i: 2 + 4 * int(o[i + 1]), 5: lambda o, i: 1 + 5 * int(o[i]), 6: lambda o, i: 4,
             7: lambda o, i: 3, 8: lambda o, i: 4 + 2 * int(o[i + 3]), 9: lambda o, i: 6, 10: lambda o, i: 3,
             11: lambda o, i: 11, 12: lambda o, i: 4, 13: lambda o, i: 1 + 5 * int(o[i]), 14: lambda o, i: 2 + 4 * int(o[i + 1])}
    o, i, out = frame.ops, 0, []
    while i < len(o) and int(o[i]) != OP_END:
        code = int(o[i])
        n = sizes[code](o, i + 1)
        if code == op:
            out.append(o[i + 1:i + 1 + n])
        i += 1 + n
    return out


# --- Données et recherche ------------------------------------------------------------------

def test_catalog(eng):
    assert eng.star_count == 9096
    assert eng.constellation_count == 88
    assert eng.dso_count == 110


@pytest.mark.parametrize("query,expected", [
    ("satur", "Saturne"), ("Saturn", "Saturne"), ("cancer", "Cancer"), ("crabe", "Cancer"),
    ("betelgeuse", "Bételgeuse"), ("BÉTELGEUSE", "Bételgeuse"), ("etoile polaire", "Polaris"),
    ("ursa major", "Grande Ourse"), ("UMa", "Grande Ourse"), ("lune", "Lune"), ("α CMa", "Sirius"), ("alpha cma", "Sirius"), ("α¹ Cen", "Rigil Kentaurus"),
    ("l'épi", "Spica"),
    ("M31", "Galaxie d'Andromède"), ("m 31", "Galaxie d'Andromède"), ("NGC 224", "Galaxie d'Andromède"),
    ("m1", "Nébuleuse du Crabe"), ("M13", "Grand amas d'Hercule"), ("pleiades", "Pléiades"),
    ("orion nebula", "Grande nébuleuse d'Orion"), ("praesepe", "Amas de la Crèche"), ("M2", "M2"),
])
def test_search(eng, query, expected):
    assert eng.name(eng.search(query)[0]) == expected


def test_search_empty_lists_everything(eng):
    names = [eng.name(i) for i in eng.search("", 500)]
    assert names[:2] == ["Soleil", "Lune"] and "Saturne" in names and "Sirius" in names
    assert "Pléiades" in names and "M110" in names         # sans nom propre, M110 s'appelle « M110 »
    assert len(names) == 9 + 88 + 110 + 216


# --- Positions ---------------------------------------------------------------------------

PLACES = {"Paris": PARIS, "Sydney": (-33.87, 151.21, 20.0), "Reykjavik": (64.15, -21.94, 10.0)}
DATES = ["2026-12-15T22:00:00Z", "2027-06-21T03:30:00Z"]


@pytest.mark.parametrize("place", PLACES)
@pytest.mark.parametrize("iso", DATES)
def test_stars_match_reference(place, iso):
    e = Engine()
    e.set_location(*PLACES[place])
    e.update(iso)
    for name in ["Sirius", "Bételgeuse", "Polaris", "Véga", "Canopus", "Acrux", "Antarès"]:
        az, alt = e.altaz(e.find(name))
        raz, ralt = ref_star(e, name, iso, *PLACES[place])
        assert alt == pytest.approx(ralt, abs=0.05), name
        if abs(ralt) < 89:
            assert abs((az - raz + 180) % 360 - 180) < 0.05, name


@pytest.mark.parametrize("iso", DATES)
def test_bodies_match_reference(eng, iso):
    eng.update(iso)
    t, obs = ref_time(iso), astronomy.Observer(*PARIS)
    for name, body in [("Soleil", "Sun"), ("Lune", "Moon"), ("Mars", "Mars"), ("Saturne", "Saturn")]:
        b = getattr(astronomy.Body, body)
        eq = astronomy.Equator(b, t, obs, True, True)
        h = astronomy.Horizon(t, obs, eq.ra, eq.dec, astronomy.Refraction.Normal)
        az, alt = eng.altaz(eng.find(name))
        assert alt == pytest.approx(h.altitude, abs=0.01), name
        assert abs((az - h.azimuth + 180) % 360 - 180) < 0.01, name


def test_polaris_altitude_is_latitude(eng):
    eng.update("2026-11-28T21:00:00Z")
    assert eng.altaz(eng.find("Polaris"))[1] == pytest.approx(PARIS[0], abs=1.0)


def test_summer_solstice_noon_sun(eng):
    eng.update("2026-06-21T11:51:00Z")
    az, alt = eng.altaz(eng.find("Soleil"))
    assert alt == pytest.approx(90 - 48.8566 + 23.44, abs=0.3)
    assert az == pytest.approx(180, abs=3)


def test_rise_set_match_reference(eng):
    iso = "2026-11-28T21:00:00Z"
    eng.update(iso)
    lines = eng.info(eng.find("Saturne"))
    r = astronomy.SearchRiseSet(astronomy.Body.Saturn, astronomy.Observer(*PARIS), astronomy.Direction.Rise,
                                ref_time(iso), 1.0)
    local = time.localtime((r.ut * 86400000.0 + 946728000000.0) / 1000)
    assert f"Lever demain à {local.tm_hour:02d}:{local.tm_min:02d}" in "\n".join(lines)


def test_info_sheets_in_french(eng):
    eng.update("2026-11-28T21:00:00Z")
    moon = eng.info(eng.find("Lune"))
    assert moon[1] == "Lune · Gibbeuse décroissante"
    assert any(l.startswith("Prochaine pleine lune : jeu. 24 déc.") for l in moon)
    cancer = eng.info(eng.find("Cancer"))
    assert cancer[1] == "Constellation du zodiaque · Cancer (Cnc)"
    assert "Étoile la plus brillante : Tarf (mag 3,5)" in cancer
    sun = eng.info(eng.find("Soleil"))
    assert any("Ne regardez jamais le Soleil" in l for l in sun)


# --- Orientation, projection, guidage -----------------------------------------------------

def test_rotation_vector_phone_upright_facing_north():
    e = Engine()
    e.set_location(*PARIS)
    e.update("2026-11-28T21:00:00Z")
    s = math.sin(math.radians(45))
    e.rotation_vector(s, 0, 0, s, 0)      # +90° autour de x : écran vertical, caméra vers le nord
    e.frame(W, H, DP)
    assert e.view_altitude == pytest.approx(0, abs=0.5)
    assert min(e.view_azimuth, 360 - e.view_azimuth) < 0.5


def test_target_centered_when_aimed(eng):
    eng.update("2026-12-15T22:00:00Z")
    sat = eng.find("Saturne")
    eng.set_target(sat)
    eng.aim_at("Saturne")
    f = eng.frame(W, H, DP)
    assert eng.target_visible and eng.target_off_axis < 0.1
    (x, y, _), = ops_of(f, OP_TARGET)
    assert x == pytest.approx(W / 2, abs=1) and y == pytest.approx(H / 2, abs=1)
    assert eng.pick(W / 2, H / 2) == sat


@pytest.mark.parametrize("d_az,d_alt,side", [(-120, 0, "right"), (120, 0, "left"), (0, 70, "down"), (0, -70, "up")])
def test_arrow_points_towards_target(eng, d_az, d_alt, side):
    """Visée décalée de la cible : la flèche doit indiquer le bon côté, même derrière ou sous le sol."""
    eng.update("2026-12-15T22:00:00Z")
    eng.set_target(eng.find("Sirius"))
    az, alt = eng.altaz(eng.find("Sirius"))
    eng.aim(az + d_az, max(-89, min(89, alt + d_alt)))
    for _ in range(40):          # la flèche se lisse sur plusieurs images
        f = eng.frame(W, H, DP)
    assert not eng.target_visible
    (arrow,) = ops_of(f, OP_ARROW)
    x, y = arrow[0], arrow[1]
    dx, dy = x - W / 2, y - H / 2
    expected = {"right": dx > abs(dy) * 0.3, "left": -dx > abs(dy) * 0.3, "down": dy > 0, "up": dy < 0}
    assert expected[side], (side, dx, dy)


def test_target_below_horizon_gives_rise_time(eng):
    eng.update("2026-11-28T13:00:00Z")      # Cancer sous l'horizon en début d'après-midi
    cnc = eng.find("Cancer")
    assert eng.altaz(cnc)[1] < 0
    eng.set_target(cnc)
    eng.refresh_guide()
    eng.aim(0, 20)
    eng.frame(W, H, DP)
    text = eng.guide_text("2026-11-28T13:00:00Z")
    assert "sous l'horizon" in text and "se lève à" in text


def test_ground_covers_screen_when_looking_down(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.aim(0, -60)
    (g,) = ops_of(eng.frame(W, H, DP), OP_GROUND)
    assert int(g[2]) == 4                    # les 4 coins de l'écran
    eng.aim(0, 60)
    assert ops_of(eng.frame(W, H, DP), OP_GROUND) == []


def test_moon_lit_area_matches_phase(eng):
    for iso in ["2026-11-13T16:30:00Z", "2026-11-17T17:30:00Z", "2026-11-21T19:00:00Z"]:
        eng.update(iso)
        eng.aim_at("Lune")
        (m,) = ops_of(eng.frame(W, H, DP, fov=20), OP_MOON)
        x, y, r, n = m[:4]
        pts = list(zip(m[4::2], m[5::2]))
        area = abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))) / 2
        k = astronomy.Illumination(astronomy.Body.Moon, ref_time(iso)).phase_fraction
        assert area / (math.pi * r * r) == pytest.approx(k, abs=0.03), iso


def test_calibration_corrects_compass_error(eng):
    eng.set_azimuth_offset(0)
    eng.update("2026-12-15T22:00:00Z")
    eng.set_target(eng.find("Sirius"))
    az, alt = eng.altaz(eng.find("Sirius"))
    eng.aim(az + 4, alt)                     # boussole fausse de 4°
    eng.frame(W, H, DP)
    ok, msg = eng.calibrate()
    assert ok and "Sirius" in msg
    eng.update("2026-12-15T22:00:00Z")       # les positions intègrent le recalage
    eng.frame(W, H, DP)
    assert eng.target_off_axis < 0.2
    eng.set_azimuth_offset(0)


def test_frame_contents_and_speed(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.set_target(0)
    eng.aim_at("Orion")
    t0 = time.perf_counter()
    for _ in range(50):
        f = eng.frame(W, H, DP)
    ms = (time.perf_counter() - t0) / 50 * 1000
    assert ops_of(f, OP_STARS) and ops_of(f, OP_LINES) and ops_of(f, OP_TEXT)
    assert "Bételgeuse" in f.labels and "Orion" in f.labels
    assert ms < 5, f"{ms:.2f} ms par image"
    print(f"\n{ms:.2f} ms par image")


def test_planet_has_ring_flag_for_saturn(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.aim_at("Saturne")
    rings = [p for p in ops_of(eng.frame(W, H, DP, fov=30), OP_PLANET) if p[5] == 1]
    assert len(rings) == 1


# --- Viseur et fiches de connaissances -------------------------------------------------------

@pytest.mark.parametrize("name,expected", [
    ("Mars", ["Mars", "Planète tellurique", "Connue depuis l'Antiquité (« la planète rouge »)"]),
    ("Saturne", ["Saturne", "Planète géante gazeuse"]),
    ("Bételgeuse", ["Bételgeuse", "Supergéante rouge · M1 Ia · Orion"]),
    ("Sirius", ["Sirius", "Étoile blanche de la séquence principale · A1 V · Grand Chien",
                "Magnitude -1,5 · à ≈ 9 années-lumière"]),
])
def test_crosshair_shows_object_facts(eng, name, expected):
    eng.update("2026-12-15T22:00:00Z")
    eng.set_target(0)
    eng.aim_at(name, 0.3, 0.2)            # visée légèrement imprécise
    eng.frame(W, H, DP)
    assert eng.name(eng.center) == name
    text = eng.center_text()
    assert text[:len(expected)] == expected, text


def test_crosshair_between_stars_names_the_constellation(eng):
    eng.update("2026-12-15T22:00:00Z")
    az, alt = eng.altaz(eng.find("Orion"))
    eng.aim(az + 2.5, alt + 1.5)           # entre les étoiles d'Orion
    eng.frame(W, H, DP)
    text = eng.center_text()
    if eng.name(eng.center) == "Orion":
        assert text[1] == "Vous visez · Constellation"
        assert "Une des 48 constellations de Ptolémée (IIe siècle)" in text
    else:                                  # une étoile faible peut se trouver là
        assert eng.center


def test_reticle_locks_on_object(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.aim_at("Saturne")
    (ret,) = ops_of(eng.frame(W, H, DP), 12)
    assert ret[3] == 1
    eng.aim(0, -80)                        # vers le sol : aucune étoile brillante proche du centre
    f = eng.frame(W, H, DP)
    if not eng.center:
        assert ops_of(f, 12)[0][3] == 0


def test_full_sheets_include_facts(eng):
    eng.update("2026-11-28T21:00:00Z")
    uranus = eng.info(eng.find("Uranus"))
    assert uranus[1] == "Planète géante de glaces"
    assert "Découverte le 13 mars 1781 par William Herschel" in uranus
    neptune = "\n".join(eng.info(eng.find("Neptune")))
    assert "Urbain Le Verrier" in neptune
    betel = eng.info(eng.find("Bételgeuse"))
    assert "Type : Supergéante rouge (M1 Ia)" in betel
    # parallaxe du catalogue trop imprécise pour Bételgeuse : pas de distance affichée
    assert not any(l.startswith("Distance") for l in betel)
    assert "Distance : ≈ 9 années-lumière" in eng.info(eng.find("Sirius"))
    cnc = eng.info(eng.find("Cancer"))
    assert cnc[1] == "Constellation du zodiaque · Cancer (Cnc)"
    assert "Superficie : 506 degrés carrés (31e sur 88)" in cnc
    cru = eng.info(eng.find("Croix du Sud"))
    assert "Plus petite des 88 constellations" in cru


# --- Ciel profond (catalogue de Messier) ---------------------------------------------------

@pytest.mark.parametrize("m,iso", [(31, "2026-12-15T22:00:00Z"), (42, "2026-12-15T22:00:00Z"),
                                   (13, "2027-06-21T03:30:00Z"), (104, "2027-06-21T03:30:00Z")])
def test_messier_positions_match_reference(eng, m, iso):
    line = next(l for l in open(os.path.join(os.path.dirname(__file__), "../../app/src/main/assets/messier.txt"),
                                encoding="utf-8") if l.startswith(f"{m}|"))
    _, ra, dec, *_ = line.split("|")
    astronomy.DefineStar(astronomy.Body.Star1, float(ra) / 15.0, float(dec), 1000)
    t, obs = ref_time(iso), astronomy.Observer(*PARIS)
    eq = astronomy.Equator(astronomy.Body.Star1, t, obs, True, True)
    h = astronomy.Horizon(t, obs, eq.ra, eq.dec, astronomy.Refraction.Normal)
    eng.update(iso)
    az, alt = eng.altaz(eng.search(f"M{m}")[0])
    assert abs(alt - h.altitude) < 0.05
    assert abs((az - h.azimuth + 180) % 360 - 180) * math.cos(math.radians(alt)) < 0.05


def test_messier_drawn_and_in_crosshair(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.set_target(0)
    eng.aim_at("Galaxie d'Andromède", 0.3, 0.2)
    f = eng.frame(W, H, DP)
    shapes = [d for op in ops_of(f, 13) for d in [op[1 + 5 * k:6 + 5 * k] for k in range(int(op[0]))]]
    assert sum(s[3] == 0 for s in shapes) >= 3                 # M31, M32 et M110
    assert "M31" in f.labels and "M110" not in f.labels        # numéros voisins non superposés
    assert eng.name(eng.center) == "Galaxie d'Andromède"
    text = eng.center_text()
    assert text[1] == "Galaxie spirale · M31 · Andromède"
    assert text[2] == "Magnitude 3,4 · à ≈ 2,5 millions d'années-lumière"
    assert text[3] == "Visible à l'œil nu"


def test_messier_full_sheet(eng):
    eng.update("2026-12-15T22:00:00Z")
    m57 = eng.info(eng.search("M57")[0])
    assert m57[0] == "Nébuleuse de l'Anneau"
    assert m57[1] == "Nébuleuse planétaire · M57 · Lyre"
    assert "Magnitude : 8,8 · Petit télescope conseillé" in m57
    assert "Taille apparente : 1,4′" in m57
    assert "Distance : ≈ 2 300 années-lumière" in m57
    m31 = eng.info(eng.search("M31")[0])
    assert "Taille apparente : 178′ (≈ 3,0°)" in m31
    assert any(l.startswith("Lever ") or l.startswith("Toujours") for l in m31)
    m2 = eng.info(eng.search("M2")[0])
    assert m2[:2] == ["M2", "Amas globulaire · Verseau"]


def test_messier_pick_by_touch(eng):
    eng.update("2026-12-15T22:00:00Z")
    eng.aim_at("Pléiades")
    eng.frame(W, H, DP)
    assert eng.name(eng.pick(W / 2, H / 2)) == "Pléiades"


# --- Contours dessinés des constellations ----------------------------------------------------

@pytest.mark.parametrize("name", ["Lion", "Orion", "Scorpion"])
def test_outline_of_aimed_constellation(eng, name):
    eng.update("2027-06-21T03:30:00Z" if name == "Scorpion" else "2026-12-15T22:00:00Z")
    eng.aim_at(name)
    f = eng.frame(W, H, DP, fov=90)
    (out,) = ops_of(f, 14)
    alpha, n = out[0], int(out[1])
    assert alpha > 0 and n > 100
    xs, ys = out[2::2], out[3::2]
    # le contour entoure la figure : il couvre une bonne part de l'écran, centré
    assert min(xs) < W / 2 < max(xs) and min(ys) < H / 2 < max(ys)
    assert not ops_of(eng.frame(W, H, DP, fov=90, lines=False), 14)     # bouton « Figures » coupé


def _constellation_names():
    path = os.path.join(os.path.dirname(__file__), "..", "..", "app", "src", "main", "assets", "constellations.txt")
    return [line.split("|")[2] for line in open(path, encoding="utf-8") if line.strip() and not line.startswith("#")]


def test_every_constellation_has_an_outline(eng):
    """Les 88 constellations ont un contour, visible quand on vise leur figure (même faible)."""
    eng.update("2026-12-15T22:00:00Z")
    names = _constellation_names()
    assert len(names) == 88
    missing = []
    for name in names:
        eng.aim_at(name)
        if not ops_of(eng.frame(W, H, DP, fov=90), 14):
            missing.append(name)
    assert not missing
