"""The pictures of Lantern Hollow as SVG text. make.py turns them into PNG files.

One metre is 128 pixels, and 64 in the far background. Colours come from PALETTE.
"""
import math
import random

PALETTE = dict(
    sky_top="#141B34", sky="#2A3361", haze="#5A5E8C", horizon="#8D86A8",
    hill="#4A4E7C", wood="#2B3056", soil="#4B4560", soil_dark="#322E48",
    grass="#5E8F7A", stone="#8C8FA3", stone_dark="#5F6279", ink="#2A2033",
    orange="#E8702A", orange_dark="#B84E1E", cream="#FBE9CF", lantern="#FFC65A")
P = PALETTE


def svg(width, height, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}">{body}</svg>')


def path(d, fill, more=""):
    return f'<path d="{d}" fill="{fill}" {more}/>'


def gradient(name, stops):
    """From top to bottom."""
    inner = "".join(f'<stop offset="{at}" stop-color="{P[color]}"/>' for at, color in stops)
    return f'<defs><linearGradient id="{name}" x2="0" y2="1">{inner}</linearGradient></defs>'


# ---- The fox. Drawn in a cell of 192 by 192, looking right, feet on the lower edge. ----

def lantern(swing):
    return (f'<g transform="translate(163 99) rotate({swing})">'
            f'<path d="M-7 14C-7 2 7 2 7 14" fill="none" stroke="{P["ink"]}" stroke-width="3"/>'
            + path("M-10 13h20l3 6h-26z", P["ink"])
            + path("M-10 19h20v22h-20z", P["lantern"])
            + path("M0 23C6 30 5 38 0 38S-6 30 0 23z", P["cream"])
            + path("M-12 41h24v5h-24z", P["ink"]) + "</g>")


def leg(hip, foot, bend, color):
    """A leg from the hip to the paw, bent sideways by `bend`, with a dark sock."""
    (hx, hy), (fx, fy) = hip, foot
    kx, ky = (hx + fx) / 2 + bend, (hy + fy) / 2
    # The sock is the lower half of the same curve.
    mx, my = (hx + 2 * kx + fx) / 4, (hy + 2 * ky + fy) / 4
    qx, qy = (kx + fx) / 2, (ky + fy) / 2
    line = 'fill="none" stroke-linecap="round" stroke-linejoin="round"'
    return (f'<path d="M{hx} {hy}Q{kx} {ky} {fx} {fy}" stroke="{color}" stroke-width="16" {line}/>'
            f'<path d="M{mx} {my}Q{qx} {qy} {fx} {fy}h5" stroke="{P["ink"]}" stroke-width="16" {line}/>')


def fox(back, front, far_back, far_front, lift=0, pitch=0, tail=0, head=0, head_y=0, swing=0, ear=0):
    """Each paw is given as where it stands and how high it is."""
    def one(hip_x, foot, bend, color):
        return leg((hip_x, 142 - lift), (foot[0], 181 - foot[1]), bend, color)

    far = one(74, far_back, -5, P["orange_dark"]) + one(120, far_front, 3, P["orange_dark"])
    near = one(64, back, -6, P["orange"]) + one(112, front, 3, P["orange"])
    tail_shape = (
        f'<g transform="rotate({tail} 58 122)">'
        + path("M66 126C42 136 14 122 8 92C4 68 14 46 34 36C34 54 46 62 56 76C68 92 76 112 66 126z", P["orange"])
        + path("M8.500 94C4 68 14 46 34 36C34 50 41 58 49 67C40 66 38 76 30 76C24 76 24 88 8.500 94z", P["cream"])
        + path("M66 126C42 136 20 126 11 104C28 118 48 118 62 108C68 114 70 120 66 126z", P["orange_dark"])
        + "</g>")
    body = (
        path("M46 128C46 106 66 100 88 104C106 107 122 100 134 110C144 124 138 146 120 151C100 157 72 158 58 152"
             "C49 148 46 138 46 128z", P["orange"])
        + path("M50 141C66 146 96 146 116 138C124 134 130 126 137 116C142 130 136 146 120 151C100 157 72 158 58 152"
               "C53 150 51 146 50 141z", P["orange_dark"])
        + path("M136 108C146 124 138 146 121 151C112 142 112 122 122 108z", P["cream"]))
    far_ear = (f'<g transform="rotate({ear} 138 64)">'
               + path("M134 66C136 50 142 38 151 31C157 42 160 56 158 72z", P["orange_dark"])
               + path("M145 37C147 34.500 149 32.500 151 31C153.500 35.500 155.500 40.500 156.700 46z", P["ink"]) + "</g>")
    near_ear = (f'<g transform="rotate({ear} 122 68)">'
                + path("M107 82C104 60 107 42 114 28C126 36 136 48 141 64z", P["orange"])
                + path("M113 72C111 58 113 46 116 39C124 45 130 54 133 63z", P["ink"]) + "</g>")
    face = (
        path("M106 86C104 66 122 55 141 60C155 64 160 74 176 86C181 90 180 96 173 97C158 100 150 109 134 108"
             "C116 107 107 100 106 86z", P["orange"])
        + path("M181 91C180 95 178 96 173 97C158 100 150 109 134 108C118 107 109 101 107 91C118 99 132 97 139 90"
               "C146 84 158 88 166 87C172 86 178 87 181 91z", P["cream"])
        + f'<ellipse cx="176" cy="88.500" rx="5.500" ry="4.700" fill="{P["ink"]}"/>'
        + f'<ellipse cx="146" cy="80" rx="4.200" ry="5.400" fill="{P["ink"]}"/>'
        + f'<circle cx="147.600" cy="77.800" r="1.500" fill="{P["cream"]}"/>')
    head_group = (f'<g transform="translate(0 {head_y}) rotate({head} 122 104)">'
                  + far_ear + lantern(swing - head - pitch) + face + near_ear + "</g>")
    moved = f'<g transform="translate(0 {-lift}) rotate({pitch} 92 130)">'
    return (f'<g transform="translate(96 192) scale(.82) translate(-94 -189)">{moved}{tail_shape}</g>{far}'
            f'{moved}{body}</g>{near}{moved}{head_group}</g></g>')


def fox_strip():
    standing = dict(back=(62, 0), front=(116, 0), far_back=(76, 0), far_front=(128, 0))
    cells = (
        fox(**standing),
        fox(**standing, lift=-2.5, tail=-7, head_y=1.5, swing=2, ear=-3),
        # Running: reaching out, landing, gathered, pushing off.
        fox((30, 8), (150, 11), (42, 13), (158, 5), lift=6, pitch=-3, tail=-30, swing=16, ear=-14),
        fox((52, 16), (128, 0), (66, 20), (112, 2), pitch=5, tail=-24, head=-3, swing=5, ear=-8),
        fox((96, 5), (92, 14), (106, 2), (82, 20), lift=5, pitch=1, tail=-18, head=-1, swing=-9, ear=-4),
        fox((54, 0), (134, 20), (66, 0), (144, 24), lift=2, pitch=-6, tail=-26, head=3, swing=3, ear=-10),
        # Jumping up and falling.
        fox((38, 2), (138, 40), (50, 0), (150, 44), lift=8, pitch=-17, tail=-26, head=8, swing=22, ear=-16),
        fox((48, 34), (140, 14), (60, 38), (150, 18), lift=12, pitch=11, tail=6, head=-6, swing=-14, ear=10))
    return svg(1536, 192, "".join(
        f'<svg x="{i * 192}" width="192" height="192" viewBox="0 0 192 192">{c}</svg>' for i, c in enumerate(cells)))


# ---- Things in the scene ----

def coin_strip():
    """Four steps of a turn, each in a cell of 64."""
    cells = ""
    for i, half in enumerate((21, 15, 5, 15)):
        x, edge = 32 + 64 * i, (0, 3.5, 3.5, -3.5)[i]
        cells += f'<ellipse cx="{x + edge}" cy="32" rx="{half}" ry="21" fill="{P["orange_dark"]}"/>'
        cells += f'<ellipse cx="{x}" cy="32" rx="{half}" ry="21" fill="{P["lantern"]}"/>'
        if half > 5:
            cells += (f'<g transform="translate({x} 32) scale({half / 21:.3f} 1)">'
                      + path("M0 -13C9 -3 8 11 0 11S-9 -3 0 -13z", P["orange"])
                      + path("M0 -3C4 2 4 8 0 8S-4 2 0 -3z", P["cream"]) + "</g>")
    return svg(256, 64, cells)


def glow():
    stops = "".join(f'<stop offset="{t / 10}" stop-color="{P["lantern"]}" stop-opacity="{.55 * (1 - t / 10) ** 2.2:.4f}"/>'
                    for t in range(11))
    return svg(256, 256, f'<defs><radialGradient id="g">{stops}</radialGradient></defs>'
               '<rect width="256" height="256" fill="url(#g)"/>')


def blades(width, base, seed, tallest):
    """Tufts of grass, none of them across the ends, so that the picture can be repeated."""
    rng, out, x = random.Random(seed), "", 10.0
    while x < width - 40:
        for _ in range(rng.choice((2, 3, 3, 4))):
            h, lean = rng.uniform(.45, 1) * tallest, rng.uniform(-7, 7)
            out += (f"M{x:.1f} {base + 4}Q{x + 1:.1f} {base - h / 2:.1f} {x + lean:.1f} {base - h:.1f}"
                    f"Q{x + 5:.1f} {base - h / 2:.1f} {x + 6:.1f} {base + 4}z")
            x += rng.uniform(4, 7)
        x += rng.uniform(4, 30)
    return out


def turf(width, top, depth, seed):
    """Grass that hangs over the earth in uneven points. Repeats without a seam."""
    rng, middle, x = random.Random(seed), top + depth * .4, float(width)
    d = f"M0 {top}H{width}V{middle:.1f}"
    while x > 0:
        w = min(x, rng.uniform(14, 34))
        if x - w < 14:
            w = x
        tip, low = x - w * rng.uniform(.35, .65), top + depth * rng.uniform(.6, 1.1)
        d += (f"Q{x - w * .1:.1f} {low - 4:.1f} {tip:.1f} {low:.1f}"
              f"Q{x - w * .9:.1f} {low - 4:.1f} {x - w:.1f} {middle:.1f}")
        x -= w
    return d + "z"


def ground():
    """Four metres square, repeating sideways. The fox stands 24 pixels below the upper edge."""
    w, top = 512, 24
    body = gradient("g", ((.05, "soil"), (.7, "soil_dark"))) + f'<rect y="{top}" width="{w}" height="{w - top}" fill="url(#g)"/>'
    for x, y, r in ((70, 120, 17), (96, 133, 9), (236, 196, 22), (398, 112, 13), (452, 236, 19), (330, 290, 15),
                    (120, 300, 24), (152, 318, 11)):
        body += f'<ellipse cx="{x}" cy="{y}" rx="{r}" ry="{r * .66:.1f}" fill="{P["stone_dark"]}" opacity=".55"/>'
        body += (f'<ellipse cx="{x - r * .15:.1f}" cy="{y - r * .18:.1f}" rx="{r * .72:.1f}" ry="{r * .36:.1f}" '
                 f'fill="{P["stone"]}" opacity=".35"/>')
    for x, y, bend in ((180, 50, 14), (300, 48, -12), (476, 50, 9), (28, 50, -15)):
        body += (f'<path d="M{x} {y}q{bend} 30 {bend * .3:.1f} 62" fill="none" stroke="{P["soil_dark"]}" '
                 'stroke-width="4" stroke-linecap="round"/>')
    body += path(turf(w, top, 34, 2), P["ink"], 'opacity=".35" transform="translate(0 7)"')
    body += path(turf(w, top, 34, 2), P["grass"]) + path(blades(w, top + 2, 7, 24), P["grass"])
    return svg(w, w, body)


def ledge():
    """Three metres wide. The fox stands 24 pixels below the upper edge."""
    w, top = 384, 24
    under = "C322 80 298 74 280 84C258 98 236 88 214 92C186 98 168 84 142 84C118 86 104 70 78 70"
    body = '<g transform="translate(0 8)">' + path(f"M8 26H376C378 56 356 62 338 66{under}C50 70 6 62 8 26z", P["soil"])
    body += path(f"M20 54C60 62 90 58 120 68C170 78 230 74 272 68C310 62 350 60 372 46C366 58 350 62 338 66{under}"
                 "C50 70 24 66 20 54z", P["soil_dark"])
    body += f'</g><clipPath id="c"><rect y="{top}" width="{w}" height="80" rx="14"/></clipPath><g clip-path="url(#c)">'
    body += path(turf(w, top, 28, 5), P["ink"], 'opacity=".35" transform="translate(0 6)"')
    body += path(turf(w, top, 28, 5), P["grass"]) + "</g>"
    body += f'<g transform="translate(14 0)">{path(blades(w - 20, top + 2, 11, 24), P["grass"])}</g>'
    return svg(w, 120, body)


def branch(rng, x, y, angle, length, width, depth, out):
    if depth == 0:
        return
    x2, y2 = x + math.cos(angle) * length, y - math.sin(angle) * length
    side = rng.uniform(-.12, .12) * length
    mx, my = (x + x2) / 2 + math.sin(angle) * side, (y + y2) / 2 + math.cos(angle) * side
    out.append(f'<path d="M{x:.1f} {y:.1f}Q{mx:.1f} {my:.1f} {x2:.1f} {y2:.1f}" stroke-width="{width:.1f}"/>')
    for turn in (rng.uniform(.28, .6), -rng.uniform(.28, .6)):
        branch(rng, x2, y2, angle + turn, length * rng.uniform(.62, .8), width * .64, depth - 1, out)


def tree():
    """Two metres wide and four high, with the roots on the lower edge."""
    out = []
    branch(random.Random(23), 128, 392, math.pi / 2 + .05, 92, 22, 6, out)
    return svg(256, 512, path("M96 512C112 496 112 440 116 384H140C142 440 148 496 166 512z", P["wood"])
               + f'<g fill="none" stroke="{P["wood"]}" stroke-linecap="round">{"".join(out)}</g>')


def sign():
    """One metre, pointing right. The post stands on the lower edge."""
    return svg(128, 128, path("M57 40h14v88h-14z", P["soil_dark"]) + path("M14 26h78l24 22-24 22h-78z", P["soil"])
               + path("M14 62h86l-8 8h-78z", P["soil_dark"])
               + f'<path d="M32 46h44M64 36l12 10-12 10" fill="none" stroke="{P["cream"]}" stroke-width="6" '
               'stroke-linecap="round" stroke-linejoin="round"/>')


def stone():
    """Two metres of weathered stone, repeating both ways. The blocks themselves are modelled, not painted."""
    rng, size = random.Random(9), 256
    body = f'<rect width="{size}" height="{size}" fill="#A6A9BC"/>'
    for _ in range(150):
        x, y, r = rng.uniform(0, size), rng.uniform(0, size), rng.uniform(4, 22)
        fill, strength = rng.choice(((P["stone"], .16), (P["stone_dark"], .07), ("#C3C6D6", .13)))
        for dx in (-size, 0, size):
            for dy in (-size, 0, size):
                if -r < x + dx < size + r and -r < y + dy < size + r:
                    body += (f'<ellipse cx="{x + dx:.1f}" cy="{y + dy:.1f}" rx="{r:.1f}" ry="{r * .4:.1f}" '
                             f'fill="{fill}" opacity="{strength}"/>')
    return svg(size, size, body)


# ---- Far away ----

def sky():
    """28 by 14 metres, so that it fills a view 11.25 high in any window up to 2.4 times as wide as high."""
    rng, w, h = random.Random(31), 1792, 896
    body = gradient("s", ((0, "sky_top"), (.3, "sky"), (.5, "haze"), (.68, "horizon")))
    body += f'<rect width="{w}" height="{h}" fill="url(#s)"/>'
    for _ in range(120):
        x, y = rng.uniform(0, w), h * .5 * rng.random() ** 1.3
        body += (f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{rng.choice((.9, .9, 1.2, 1.8))}" fill="#DCE0F5" '
                 f'opacity="{rng.uniform(.3, .9) * (1 - y / h / .56):.2f}"/>')
    return svg(w, h, body)


def ridge(width, height, base, waves):
    points = (f"{x} {wave(x, width, base, waves):.1f}" for x in range(0, width + 1, 16))
    return f"M0 {height}L" + "L".join(points) + f"L{width} {height}z"


def wave(x, width, base, waves):
    return base + sum(a * math.sin(x / width * math.tau * k + p) for a, k, p in waves)


def fir(x, y, h):
    out = f"M{x - 2.5:.1f} {y - h * .15:.1f}h5v{h * .15 + 4:.1f}h-5z"
    for step in range(4):
        top, bottom, r = y - h * (1 - step * .2), y - h * (.62 - step * .17), h * (.12 + step * .055)
        out += f"M{x:.1f} {top:.1f}L{x + r:.1f} {bottom:.1f}Q{x:.1f} {bottom - h * .05:.1f} {x - r:.1f} {bottom:.1f}z"
    return out


def hills():
    """32 by 6 metres, repeating sideways: a far ridge in haze and a near one with firs."""
    rng, w, h, count = random.Random(12), 2048, 384, 30
    far, near = ((34, 2, .4), (20, 5, 1.9), (7, 11, .2)), ((22, 3, 2.2), (12, 7, .9))
    trees = ""
    for i in range(count):
        x = i * w / count + 90 * math.sin(i * 1.7) * rng.random()
        tall = rng.uniform(56, 92) + 44 * rng.random() ** 2
        for shift in (-w, 0, w):  # Those over an edge appear on both sides.
            if -60 < x + shift < w + 60:
                trees += path(fir(x + shift, wave(x, w, 280, near) + 4, tall), P["wood"])
    return svg(w, h, gradient("h", ((.2, "hill"), (.8, "haze"))) + path(ridge(w, h, 130, far), "url(#h)")
               + path(ridge(w, h, 280, near), P["wood"]) + trees)


PICTURES = {"fox": fox_strip, "coin": coin_strip, "glow": glow, "ground": ground, "ledge": ledge, "tree": tree,
            "sign": sign, "stone": stone, "sky": sky, "hills": hills}
