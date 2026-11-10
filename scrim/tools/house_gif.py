#!/usr/bin/env python3
"""Pack a house-raw sequence into a looping GIF. Needs Pillow and numpy.

The palette is 256 colours, nearest-colour, no dither. The house paper and
the three construction-grid blends are reserved entries, so an exact
#FAFAFA / #E0E0E0 / #E4E4E4 / #E9E9EA pixel stays that colour. GIF delay is
3 centiseconds (33.3 fps). Usage: house_gif.py <raw> <gif> [cell]
"""

import sys
import numpy as np
from PIL import Image

RESERVED = (
    (0xFA, 0xFA, 0xFA),  # GRAPHITE_BG
    (0xE0, 0xE0, 0xE0),  # large, coverage 66 of #969698
    (0xE4, 0xE4, 0xE4),  # medium, coverage 56
    (0xE9, 0xE9, 0xEA),  # small, coverage 41
    (0xE9, 0xEC, 0xEF),  # panel
    (0x38, 0x38, 0xD6),  # blue square
)

DELAY_CS = 3


def read_header(f):
    line = f.readline()
    parts = line.split()
    if len(parts) != 4 or parts[0] != b"house-raw":
        raise SystemExit("house_gif.py: expected a house-raw header")
    return int(parts[1]), int(parts[2]), int(parts[3])


def load_rgb(f, w, h):
    n = w * h * 3
    buf = f.read(n)
    if len(buf) != n:
        raise SystemExit("house_gif.py: short frame")
    return Image.frombytes("RGB", (w, h), buf)


def build_palette(sample):
    q = sample.quantize(colors=256 - len(RESERVED), method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    raw = q.getpalette()
    colors = []
    seen = set(RESERVED)
    for i in range(256 - len(RESERVED)):
        rgb = (raw[3 * i], raw[3 * i + 1], raw[3 * i + 2])
        if rgb in seen:
            continue
        seen.add(rgb)
        colors.append(rgb)
    pal = list(RESERVED) + colors
    while len(pal) < 256:
        pal.append((0, 0, 0))
    flat = []
    for r, g, b in pal[:256]:
        flat.extend((r, g, b))
    img = Image.new("P", (1, 1))
    img.putpalette(flat)
    return img, pal[:256]


def force_reserved(im, q):
    """Pillow's palette convert uses a coarse inverse map, which collapses
     the #E0/#E4/#E9/#FA marks onto one another. Exact source pixels are
     written back to their reserved indices afterwards."""
    src = np.frombuffer(im.tobytes(), dtype=np.uint8).reshape(-1, 3)
    idx = np.frombuffer(q.tobytes(), dtype=np.uint8).copy()
    for i, color in enumerate(RESERVED):
        mask = (src[:, 0] == color[0]) & (src[:, 1] == color[1]) & (src[:, 2] == color[2])
        idx[mask] = np.uint8(i)
    out = Image.frombytes("P", im.size, idx.tobytes())
    out.putpalette(q.getpalette())
    return out


def main():
    if len(sys.argv) not in (3, 4):
        raise SystemExit("usage: house_gif.py <raw> <gif> [cell]")
    with open(sys.argv[1], "rb") as f:
        w, h, n = read_header(f)
        data_at = f.tell()
        step = max(1, n // 8)
        acc = None
        used = 0
        for i in range(n):
            im = load_rgb(f, w, h)
            if i % step == 0:
                small = im.resize((w // 2, h // 2), Image.Resampling.BOX)
                if acc is None:
                    acc = Image.new("RGB", (small.width * 8, small.height))
                acc.paste(small, (small.width * used, 0))
                used += 1
                if used == 8:
                    break
        if acc is None:
            raise SystemExit("house_gif.py: no frames")
        sample = acc.crop((0, 0, acc.width, acc.height))
        pal_img, pal = build_palette(sample)
        f.seek(data_at)
        frames = []
        for i in range(n):
            im = load_rgb(f, w, h)
            frames.append(force_reserved(im, im.quantize(palette=pal_img, dither=Image.Dither.NONE)))
            if i % 30 == 0:
                print(f"house_gif.py: quantized {i}/{n}", file=sys.stderr)
    frames[0].save(
        sys.argv[2],
        save_all=True,
        append_images=frames[1:],
        duration=DELAY_CS * 10,
        loop=0,
        disposal=1,
        optimize=False,
    )
    cell = int(sys.argv[3]) if len(sys.argv) == 4 else (20 if w >= 960 else 10)
    check(sys.argv[2], w, h, n, pal, cell)


def check(path, w, h, n, pal, cell):
    g = Image.open(path)
    delays = []
    grays = {c: 0 for c in RESERVED[:4]}
    for i in range(n):
        g.seek(i)
        delays.append(g.info.get("duration"))
        rgb = g.convert("RGB")
        if i == 0 or i == n // 2:
            px = rgb.load()
            samples = {
                "large": px[0, 0],
                "paper": px[cell // 2, cell // 2],
                "medium": px[2 * cell, 0],
                "small": px[cell, 0],
            }
            print(f"frame {i}", samples, file=sys.stderr)
            for name, expect in (
                ("large", RESERVED[1]),
                ("paper", RESERVED[0]),
                ("medium", RESERVED[2]),
                ("small", RESERVED[3]),
            ):
                if samples[name] != expect:
                    raise SystemExit(f"house_gif.py: {name} is {samples[name]}, wanted {expect}")
            hist = rgb.getcolors(w * h)
            if hist:
                for count, color in hist:
                    if color in grays:
                        grays[color] = count
    print("delay_ms", sorted(set(delays)), "gray_counts", grays, file=sys.stderr)
    for color, count in grays.items():
        if count < 1:
            raise SystemExit(f"house_gif.py: missing reserved color {color}")
    missing = [c for c in RESERVED if c not in pal]
    if missing:
        raise SystemExit(f"house_gif.py: palette dropped {missing}")


if __name__ == "__main__":
    main()
