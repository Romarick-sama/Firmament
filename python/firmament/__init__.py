"""
Liaison Python (ctypes) du cœur C de Firmament.

Permet de tester le moteur et de générer des aperçus d'écran sur ordinateur, avec exactement le
même code que celui qui tourne dans l'application Android.

    from firmament import Engine
    e = Engine()                      # charge les données de app/src/main/assets
    e.set_location(48.8566, 2.3522)
    e.update("2026-12-15T22:00:00Z")
    e.aim_at("Orion")
    ops, labels = e.frame(1080, 2340, density=2.75)

La bibliothèque est compilée par :  cmake -S core -B core/build && cmake --build core/build
"""
from __future__ import annotations

import ctypes as C
import os
from dataclasses import dataclass
from datetime import datetime, timezone

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSETS = os.path.join(ROOT, "app", "src", "main", "assets")

KIND_SUN, KIND_MOON, KIND_PLANET, KIND_STAR, KIND_CONSTELLATION, KIND_DSO = 1, 2, 3, 4, 5, 6
(OP_END, OP_BACKGROUND, OP_GROUND, OP_HORIZON, OP_LINES, OP_STARS, OP_TEXT, OP_SUN, OP_MOON,
 OP_PLANET, OP_TARGET, OP_ARROW, OP_RETICLE, OP_DSO, OP_OUTLINE) = range(15)
TEXT_LABEL, TEXT_CONSTELLATION, TEXT_CARDINAL, TEXT_CARDINAL_MINOR, TEXT_GUIDE, TEXT_DSO = range(6)
DSO_GALAXY, DSO_GLOBULAR, DSO_OPEN, DSO_NEBULA, DSO_PLANETARY = range(5)
FLAG_ANIMATING, FLAG_TARGET_ENTERED = 1, 2


class View(C.Structure):
    _fields_ = [("width", C.c_float), ("height", C.c_float), ("density", C.c_float),
                ("fov_long_deg", C.c_float), ("camera_aspect", C.c_float),
                ("camera_active", C.c_int), ("show_lines", C.c_int), ("time_ms", C.c_double)]


def _find_library() -> str:
    env = os.environ.get("FIRMAMENT_LIB")
    if env and os.path.isfile(env):
        return env
    for name in ("libfirmament.so", "libfirmament.dylib", "firmament.dll"):
        p = os.path.join(ROOT, "core", "build", name)
        if os.path.isfile(p):
            return p
    raise FileNotFoundError("libfirmament introuvable : cmake -S core -B core/build && cmake --build core/build")


def _load():
    lib = C.CDLL(_find_library())
    p, i, d, f, s = C.c_void_p, C.c_int, C.c_double, C.c_float, C.c_char_p
    sigs = {
        "fm_create": (p, []), "fm_destroy": (None, [p]),
        "fm_load_stars": (i, [p, s, C.c_size_t]), "fm_load_constellations": (i, [p, s, C.c_size_t]),
        "fm_load_names": (i, [p, s, C.c_size_t]), "fm_load_facts": (i, [p, s, C.c_size_t]),
        "fm_center": (i, [p]), "fm_center_text": (i, [p, s, i]),
        "fm_star_count": (i, [p]), "fm_constellation_count": (i, [p]),
        "fm_load_messier": (i, [p, s, C.c_size_t]), "fm_dso_count": (i, [p]),
        "fm_load_outlines": (i, [p, s, C.c_size_t]),
        "fm_set_location": (None, [p, d, d, d, i]), "fm_set_declination": (None, [p, d]),
        "fm_set_azimuth_offset": (None, [p, d]), "fm_get_azimuth_offset": (d, [p]),
        "fm_update": (None, [p, d]),
        "fm_orient_rotation_vector": (None, [p, f, f, f, f, i]),
        "fm_orient_matrix": (None, [p, C.POINTER(f), i]), "fm_orient_aim": (None, [p, d, d, d]),
        "fm_frame": (i, [p, C.POINTER(View), C.POINTER(f), i]), "fm_frame_labels": (s, [p]),
        "fm_frame_flags": (i, [p]), "fm_view_azimuth": (d, [p]), "fm_view_altitude": (d, [p]),
        "fm_set_target": (None, [p, i]), "fm_get_target": (i, [p]),
        "fm_target_visible": (i, [p]), "fm_target_off_axis": (f, [p]),
        "fm_pick": (i, [p, f, f]), "fm_search": (i, [p, s, C.POINTER(i), i]),
        "fm_name": (s, [p, i]), "fm_describe_short": (i, [p, i, s, i]),
        "fm_altaz": (i, [p, i, C.POINTER(d), C.POINTER(d)]),
        "fm_info": (i, [p, i, s, i]), "fm_refresh_guide": (None, [p]),
        "fm_guide_text": (i, [p, d, s, i]), "fm_status_text": (i, [p, d, s, i]),
        "fm_calibrate": (i, [p, s, i]),
    }
    for name, (res, args) in sigs.items():
        fn = getattr(lib, name)
        fn.restype, fn.argtypes = res, args
    return lib


_lib = None


def lib():
    global _lib
    if _lib is None:
        _lib = _load()
    return _lib


def to_ms(when) -> float:
    if isinstance(when, (int, float)):
        return float(when)
    if isinstance(when, str):
        when = datetime.fromisoformat(when.replace("Z", "+00:00"))
    if when.tzinfo is None:
        when = when.replace(tzinfo=timezone.utc)
    return when.timestamp() * 1000.0


@dataclass
class Frame:
    ops: list[float]
    labels: list[str]
    flags: int


class Engine:
    def __init__(self, assets: str = ASSETS):
        self._lib = lib()
        self._h = self._lib.fm_create()
        for fn, name in (("fm_load_stars", "stars.csv"), ("fm_load_constellations", "constellations.txt"),
                         ("fm_load_names", "names.txt"), ("fm_load_facts", "facts.txt"),
                         ("fm_load_messier", "messier.txt"), ("fm_load_outlines", "outlines.txt")):
            data = open(os.path.join(assets, name), "rb").read()
            if getattr(self._lib, fn)(self._h, data, len(data)) < 0:
                raise RuntimeError(f"échec du chargement de {name}")
        self._buf = (C.c_float * 200_000)()

    def __del__(self):
        if getattr(self, "_h", None):
            self._lib.fm_destroy(self._h)
            self._h = None

    # --- paramètres -------------------------------------------------------------------
    @property
    def star_count(self): return self._lib.fm_star_count(self._h)

    @property
    def constellation_count(self): return self._lib.fm_constellation_count(self._h)

    @property
    def dso_count(self): return self._lib.fm_dso_count(self._h)

    def set_location(self, lat, lon, alt_m=0.0, is_default=False):
        self._lib.fm_set_location(self._h, lat, lon, alt_m, int(is_default))

    def set_declination(self, deg): self._lib.fm_set_declination(self._h, deg)

    def set_azimuth_offset(self, deg): self._lib.fm_set_azimuth_offset(self._h, deg)

    @property
    def azimuth_offset(self): return self._lib.fm_get_azimuth_offset(self._h)

    def update(self, when): self._lib.fm_update(self._h, to_ms(when))

    # --- orientation --------------------------------------------------------------------
    def aim(self, az, alt, roll=0.0): self._lib.fm_orient_aim(self._h, az, alt, roll)

    def aim_at(self, name, d_az=0.0, d_alt=0.0, roll=0.0):
        az, alt = self.altaz(self.find(name))
        self.aim(az + d_az, alt + d_alt, roll)

    def rotation_vector(self, x, y, z, w, display_rotation=0):
        self._lib.fm_orient_rotation_vector(self._h, x, y, z, w, display_rotation)

    # --- objets -------------------------------------------------------------------------
    def search(self, query, limit=50):
        out = (C.c_int * limit)()
        n = self._lib.fm_search(self._h, query.encode(), out, limit)
        return list(out[:n])

    def find(self, name) -> int:
        for i in self.search(name):
            if self.name(i) == name:
                return i
        raise KeyError(name)

    def name(self, id_): return self._lib.fm_name(self._h, id_).decode()

    def describe_short(self, id_):
        b = C.create_string_buffer(256)
        self._lib.fm_describe_short(self._h, id_, b, 256)
        return b.value.decode()

    def altaz(self, id_):
        az, alt = C.c_double(), C.c_double()
        if not self._lib.fm_altaz(self._h, id_, C.byref(az), C.byref(alt)):
            raise ValueError(id_)
        return az.value, alt.value

    def info(self, id_):
        b = C.create_string_buffer(4096)
        self._lib.fm_info(self._h, id_, b, 4096)
        return b.value.decode().split("\n")

    def set_target(self, id_): self._lib.fm_set_target(self._h, id_ or 0)

    def refresh_guide(self): self._lib.fm_refresh_guide(self._h)

    @property
    def target_visible(self): return bool(self._lib.fm_target_visible(self._h))

    @property
    def target_off_axis(self): return self._lib.fm_target_off_axis(self._h)

    def guide_text(self, now):
        b = C.create_string_buffer(512)
        self._lib.fm_guide_text(self._h, to_ms(now), b, 512)
        return b.value.decode()

    def status_text(self, now):
        b = C.create_string_buffer(512)
        self._lib.fm_status_text(self._h, to_ms(now), b, 512)
        return b.value.decode()

    def calibrate(self):
        b = C.create_string_buffer(512)
        ok = self._lib.fm_calibrate(self._h, b, 512)
        return bool(ok), b.value.decode()

    def pick(self, x, y): return self._lib.fm_pick(self._h, x, y)

    @property
    def center(self):
        """Objet dans le viseur lors de la dernière image (0 = aucun)."""
        return self._lib.fm_center(self._h)

    def center_text(self):
        b = C.create_string_buffer(2048)
        self._lib.fm_center_text(self._h, b, 2048)
        return b.value.decode().split("\n") if b.value else []

    # --- rendu --------------------------------------------------------------------------
    def frame(self, width, height, density=1.0, fov=80.0, camera=False, lines=True, time_ms=0.0) -> Frame:
        v = View(width, height, density, fov, 4 / 3 if camera else 0, int(camera), int(lines), time_ms)
        n = self._lib.fm_frame(self._h, C.byref(v), self._buf, len(self._buf))
        if n > len(self._buf):
            self._buf = (C.c_float * (n * 2))()
            n = self._lib.fm_frame(self._h, C.byref(v), self._buf, len(self._buf))
        labels = self._lib.fm_frame_labels(self._h).decode().split("\n")[:-1]
        return Frame(list(self._buf[:n]), labels, self._lib.fm_frame_flags(self._h))

    @property
    def view_azimuth(self): return self._lib.fm_view_azimuth(self._h)

    @property
    def view_altitude(self): return self._lib.fm_view_altitude(self._h)
