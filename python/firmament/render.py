"""
Rendu des commandes de dessin du cœur C en image PNG (Pillow).

Même interprétation des commandes que app/.../SkyView.kt : sert aux aperçus d'écran du README
et aux tests visuels, sans téléphone ni émulateur.
"""
from __future__ import annotations

import os

from PIL import Image, ImageDraw, ImageFont

from . import (DSO_GALAXY, DSO_GLOBULAR, DSO_NEBULA, DSO_OPEN, OP_ARROW, OP_BACKGROUND, OP_DSO, OP_END,
               OP_GROUND, OP_HORIZON, OP_LINES, OP_MOON, OP_OUTLINE, OP_PLANET, OP_RETICLE, OP_STARS, OP_SUN, OP_TARGET,
               OP_TEXT, TEXT_CARDINAL, TEXT_CARDINAL_MINOR, TEXT_CONSTELLATION, TEXT_DSO, TEXT_GUIDE, Frame)

DSO_RGB = (190, 170, 255)

_FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
    "C:/Windows/Fonts/arial.ttf",
]


def _font(size):
    for p in _FONT_CANDIDATES:
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def _rgb(v, alpha=255):
    v = int(v)
    return ((v >> 16) & 255, (v >> 8) & 255, v & 255, int(alpha))


def _card(img, lines, density):
    """Reproduit la fiche du viseur de l'application (aperçu seulement)."""
    d = ImageDraw.Draw(img, "RGBA")
    sp = density
    w, h = img.size
    fonts = [_font(int(18 * sp)), _font(int(13 * sp)), _font(int(13 * sp))]
    pad, gap = int(14 * sp), int(4 * sp)
    heights = [int((22 if i == 0 else 17) * sp) for i in range(len(lines))]
    box_h = 2 * pad + sum(heights) + gap
    x0, y1 = int(12 * sp), h - int(100 * sp)
    y0 = y1 - box_h
    d.rounded_rectangle((x0, y0, w - x0, y1), radius=int(16 * sp), fill=(14, 18, 32, 200),
                        outline=(255, 200, 80, 110), width=max(1, int(sp)))
    y = y0 + pad
    for i, line in enumerate(lines):
        col = (255, 255, 255) if i == 0 else (255, 200, 80) if i == 1 else (216, 222, 234)
        d.text((x0 + pad, y), line, font=fonts[min(i, 2)], fill=col)
        y += heights[i] + (gap if i == 1 else 0)


def render(frame: Frame, width: int, height: int, density: float = 2.75, camera_bg=None,
           card=None) -> Image.Image:
    img = Image.new("RGBA", (width, height), (0, 0, 0, 255))
    if camera_bg is not None:
        img.paste(camera_bg.resize((width, height)))
    layer = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    sp = density
    fonts = {
        "label": _font(int(12 * sp)), "con": _font(int(11 * sp)), "card": _font(int(18 * sp)),
        "card2": _font(int(13 * sp)), "guide": _font(int(14 * sp)),
    }
    ops = frame.ops
    i = 0

    def take(n):
        nonlocal i
        v = ops[i:i + n]
        i += n
        return v

    def circle(x, y, r, fill=None, outline=None, width_=1):
        d.ellipse((x - r, y - r, x + r, y + r), fill=fill, outline=outline, width=max(1, int(width_)))

    def label(style, x, y, text):
        if style == TEXT_CONSTELLATION:
            f, col, anchor, text = fonts["con"], (160, 190, 255, 170), "ms", text.upper()
        elif style == TEXT_CARDINAL:
            f, col, anchor = fonts["card"], (170, 240, 170, 255), "ms"
        elif style == TEXT_CARDINAL_MINOR:
            f, col, anchor = fonts["card2"], (170, 240, 170, 255), "ms"
        elif style == TEXT_GUIDE:
            f, col, anchor = fonts["guide"], (255, 200, 80, 255), "ms"
        elif style == TEXT_DSO:
            f, col, anchor = fonts["con"], DSO_RGB + (200,), "ls"
        else:
            f, col, anchor = fonts["label"], (255, 255, 255, 255), "ls"
        d.text((x, y), text, font=f, fill=col, anchor=anchor, stroke_width=2, stroke_fill=(0, 0, 0, 160))

    while i < len(ops):
        op = int(take(1)[0])
        if op == OP_END:
            break
        if op == OP_BACKGROUND:
            d.rectangle((0, 0, width, height), fill=_rgb(take(1)[0]))
        elif op == OP_GROUND:
            rgb, alpha, n = take(3)
            pts = take(2 * int(n))
            d.polygon(list(zip(pts[0::2], pts[1::2])), fill=_rgb(rgb, alpha))
        elif op == OP_HORIZON:
            x0, y0, x1, y1 = take(4)
            d.line((x0, y0, x1, y1), fill=(140, 220, 140, 220), width=int(1.6 * sp))
        elif op == OP_LINES:
            style, n = take(2)
            col = (120, 170, 255, 55 if style else 120)
            for _ in range(int(n)):
                d.line(tuple(take(4)), fill=col, width=max(1, int(1.1 * sp)))
        elif op == OP_STARS:
            for _ in range(int(take(1)[0])):
                x, y, r, rgb, a = take(5)
                circle(x, y, r, fill=_rgb(rgb, a))
        elif op == OP_OUTLINE:
            alpha, n = take(2)
            for _ in range(int(n)):
                x0, y0, x1, y1 = take(4)
                d.line((x0, y0, x1, y1), fill=(176, 190, 214, int(alpha)), width=max(1, int(2.2 * sp)))
                circle(x1, y1, 1.1 * sp, fill=(176, 190, 214, int(alpha)))     # jonctions arrondies
        elif op == OP_DSO:
            for _ in range(int(take(1)[0])):
                x, y, r, shape, a = take(5)
                col, w = DSO_RGB + (int(a),), max(1, int(1.2 * sp))
                if shape == DSO_GALAXY:
                    d.ellipse((x - r, y - r * 0.5, x + r, y + r * 0.5), outline=col, width=w)
                elif shape == DSO_GLOBULAR:
                    circle(x, y, r, outline=col, width_=w)
                    d.line((x - r, y, x + r, y), fill=col, width=w)
                    d.line((x, y - r, x, y + r), fill=col, width=w)
                elif shape == DSO_OPEN:
                    for k in range(8):
                        d.arc((x - r, y - r, x + r, y + r), k * 45, k * 45 + 25, fill=col, width=w)
                elif shape == DSO_NEBULA:
                    d.rounded_rectangle((x - r, y - r, x + r, y + r), radius=r * 0.4, outline=col, width=w)
                else:
                    circle(x, y, r * 0.6, outline=col, width_=w)
                    for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                        d.line((x + dx * r * 0.6, y + dy * r * 0.6, x + dx * r, y + dy * r), fill=col, width=w)
        elif op == OP_TEXT:
            style, x, y, idx = take(4)
            label(int(style), x, y, frame.labels[int(idx)])
        elif op == OP_SUN:
            x, y, r = take(3)
            for g in (3, 2, 1):
                circle(x, y, r * (1 + g * 0.6), fill=(255, 220, 120, 40))
            circle(x, y, r, fill=(255, 236, 150, 255))
        elif op == OP_MOON:
            x, y, r, n = take(4)
            pts = take(2 * int(n))
            circle(x, y, r, fill=(48, 50, 62, 225))
            d.polygon(list(zip(pts[0::2], pts[1::2])), fill=(246, 243, 226, 255))
            circle(x, y, r, outline=(255, 255, 255, 110), width_=sp)
        elif op == OP_PLANET:
            x, y, r, rgb, a, ring = take(6)
            circle(x, y, r, fill=_rgb(rgb, a))
            if ring:
                d.ellipse((x - 2 * r, y - 0.6 * r, x + 2 * r, y + 0.6 * r), outline=_rgb(rgb, a), width=int(1.2 * sp))
        elif op == OP_TARGET:
            x, y, r = take(3)
            circle(x, y, r, outline=(255, 200, 80, 255), width_=2.5 * sp)
            circle(x, y, r * 1.4, outline=(255, 200, 80, 90), width_=2 * sp)
        elif op == OP_ARROW:
            x, y, bg = take(3)
            pts = take(8)
            circle(x, y, bg, fill=(0, 0, 0, 170))
            d.polygon(list(zip(pts[0::2], pts[1::2])), fill=(255, 200, 80, 255))
        elif op == OP_RETICLE:
            x, y, r, locked = take(4)
            col = (255, 200, 80, 230) if locked else (255, 255, 255, 150)
            w = max(1, int(1.2 * sp))
            circle(x, y, r, outline=col, width_=w)
            for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                d.line((x + dx * r * 0.57, y + dy * r * 0.57, x + dx * r * 1.57, y + dy * r * 1.57), fill=col, width=w)
        else:
            raise ValueError(f"commande inconnue {op} à la position {i - 1}")
    img.alpha_composite(layer)
    if card:
        _card(img, card, density)
    return img.convert("RGB")
