"""Writes the stone textures Examples/sunlit_hall_demo.nxa wears.

    python Examples/textures/make_textures.py

Each stone_*.jpg comes with a stone_*_h.jpg beside it: its height, white the
face of the stone and black the deepest mortar, for gfx3d.relief. Both are
made from the same blocks, so a joint in the colour is a groove in the height.

Every image tiles: the noise is periodic and the blocks wrap, so
gfx3d.use(t, size) can repeat one across a wall without a seam. Seeded, so
the same files come out each time. Needs numpy and Pillow.
"""
import os
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
N = 512


def noise(n, cells, rng):
    """Periodic value noise: a random lattice of cells x cells, smoothly
    interpolated, wrapping at the edges."""
    g = rng.random((cells, cells))
    x = np.arange(n) * cells / n
    i0 = np.floor(x).astype(int) % cells
    i1 = (i0 + 1) % cells
    f = x - np.floor(x)
    f = f * f * (3 - 2 * f)
    a = g[np.ix_(i0, i0)] * (1 - f)[None, :] + g[np.ix_(i0, i1)] * f[None, :]
    b = g[np.ix_(i1, i0)] * (1 - f)[None, :] + g[np.ix_(i1, i1)] * f[None, :]
    return a * (1 - f)[:, None] + b * f[:, None]


def fractal(n, rng, base=4, octaves=6):
    out = np.zeros((n, n))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += noise(n, base * 2 ** o, rng) * amp
        tot += amp
        amp *= 0.5
    return out / tot


def blocks(n, rows, widths, rng, mortar=0.012, stagger=True):
    """Courses of blocks. Returns (id per pixel, distance to the nearest joint)."""
    ids = np.zeros((n, n), dtype=int)
    edge = np.ones((n, n))
    yy, xx = np.mgrid[0:n, 0:n] / n
    row_h = 1.0 / rows
    nid = 0
    for r in range(rows):
        y0 = r * row_h
        # Block widths for this course, scaled to fill the row exactly.
        ws = []
        while sum(ws) < 1.0:
            ws.append(rng.uniform(*widths))
        ws = np.array(ws) / sum(ws)
        off = rng.uniform(0, 1) if stagger else 0.0
        starts = (np.cumsum(np.concatenate([[0], ws[:-1]])) + off) % 1.0
        in_row = (yy >= y0) & (yy < y0 + row_h)
        dy = np.minimum(yy - y0, y0 + row_h - yy)
        for s, w in zip(starts, ws):
            u = (xx - s) % 1.0
            mask = in_row & (u < w)
            ids[mask] = nid
            dx = np.minimum(u, w - u)
            edge[mask] = np.minimum(dx, dy)[mask]
            nid += 1
    return ids, edge


def shade_stone(ids, edge, rng, base, tint_var, n, mortar=0.007, rough=0.35, chip=0.5, spread=0.32):
    k = ids.max() + 1
    # Each block a little lighter or darker, and only a touch warmer or cooler.
    lum = 1.0 - spread / 2 + rng.random(k) * spread
    warm = (rng.random(k) - 0.5) * tint_var
    tint = np.stack([1 + warm, 1 + warm * 0.3, 1 - warm], -1) * lum[:, None]
    col = np.array(base, dtype=float)[None, None, :] * tint[ids]
    # The face: broad clouding, grain, and pits.
    cloud = fractal(n, rng, base=3, octaves=5)
    grain = fractal(n, rng, base=24, octaves=4)
    pits = fractal(n, rng, base=96, octaves=2)
    col *= (0.78 + 0.34 * cloud)[..., None]
    col *= (1 - rough * 0.35 + rough * 0.7 * grain)[..., None]
    col *= (1 - 0.22 * np.clip((0.32 - pits) / 0.08, 0, 1))[..., None]
    # Hairline cracks: where a ridge of noise is thin.
    ridge = 1 - np.abs(2 * fractal(n, rng, base=3, octaves=3) - 1)
    col *= (1 - 0.25 * np.clip((ridge - 0.985) / 0.012, 0, 1))[..., None]
    # The joint wobbles; the stone darkens softly toward it, worn round. Less
    # than a flat picture would need: the relief's light does the rest.
    e = edge + (fractal(n, rng, base=20, octaves=3) - 0.5) * 0.008 * (1 + chip)
    bevel = np.clip(e / 0.03, 0, 1) ** 0.6
    col *= (0.84 + 0.16 * bevel)[..., None]
    # Mortar: lighter and greyer than the stone, grainy.
    mort = np.array(base, dtype=float) * 0.78
    mort = mort * 0.6 + mort.mean() * 0.4
    mort = mort[None, None, :] * (0.85 + 0.3 * grain)[..., None]
    t = np.clip((e - mortar) / 0.004, 0, 1)[..., None]
    col = mort * (1 - t) + col * t
    # The height: each face a little proud or sunk of its neighbours and
    # gently uneven, rounded down to the joint, with the pits and the cracks
    # cut into it; the mortar a rough bed well below.
    hr = np.random.default_rng(k)
    chisel = fractal(n, hr, base=10, octaves=3)
    face = 0.84 + 0.12 * (hr.random(k)[ids] - 0.5) + 0.16 * (cloud - 0.5) + 0.10 * (chisel - 0.5) + 0.05 * rough * (grain - 0.5)
    face -= 0.04 * np.clip((0.32 - pits) / 0.08, 0, 1)
    round_ = np.clip(e / 0.05, 0, 1)
    round_ = np.sqrt(1 - (1 - round_) ** 2)
    stone_h = 0.18 + (face - 0.18) * round_
    bed = 0.08 + 0.06 * grain
    h = bed * (1 - t[..., 0]) + stone_h * t[..., 0]
    height = np.clip(h * 255, 0, 255).astype(np.uint8)
    return np.clip(col, 0, 255).astype(np.uint8), height


def save(name, arr):
    if isinstance(arr, tuple):
        col, height = arr
        save(name, col)
        # Grey, written as RGB: every loader gfx3d.texture uses reads that.
        save(name.replace('.jpg', '_h.jpg'), np.repeat(height[..., None], 3, -1))
        return
    Image.fromarray(arr, 'RGB').save(os.path.join(HERE, name), quality=88, optimize=True)
    print('wrote', name, os.path.getsize(os.path.join(HERE, name)), 'bytes')


def main():
    rng = np.random.default_rng(7)
    # Walls: courses of long blocks, warm sandstone.
    ids, edge = blocks(N, 4, (0.28, 0.55), rng)
    save('stone_wall.jpg', shade_stone(ids, edge, rng, (190, 160, 118), 0.10, N, spread=0.16))
    # Floor: big square-ish flagstones, greyer and more worn.
    ids, edge = blocks(N, 2, (0.4, 0.65), rng)
    save('stone_floor.jpg', shade_stone(ids, edge, rng, (176, 156, 126), 0.14, N, mortar=0.008, rough=0.5, chip=0.8))
    # Pillars: drums stacked without a stagger, a column's joints.
    ids, edge = blocks(N, 3, (1.0, 1.0), rng, stagger=False)
    save('stone_pillar.jpg', shade_stone(ids, edge, rng, (196, 168, 126), 0.10, N, rough=0.25))
    # Stair treads: one block per course, heavily worn.
    ids, edge = blocks(N, 2, (0.5, 0.9), rng)
    save('stone_step.jpg', shade_stone(ids, edge, rng, (184, 160, 124), 0.12, N, rough=0.45, chip=1.0))
    # Ceiling: darker, rougher.
    ids, edge = blocks(N, 3, (0.3, 0.6), rng)
    save('stone_ceiling.jpg', shade_stone(ids, edge, rng, (150, 128, 100), 0.08, N, rough=0.55, spread=0.14))
    # Iron for the window bars: dark, with rust coming through.
    rust = fractal(N, rng, base=6)
    pits = fractal(N, rng, base=48, octaves=2)
    iron = np.stack([70 + 70 * rust, 58 + 34 * rust, 48 + 14 * rust], -1) * (0.75 + 0.35 * pits)[..., None]
    pitted = np.clip(0.55 + 0.45 * (1 - np.clip((0.4 - pits) / 0.15, 0, 1)) - 0.15 * rust, 0, 1)
    save('iron.jpg', (np.clip(iron, 0, 255).astype(np.uint8), (pitted * 255).astype(np.uint8)))


if __name__ == '__main__':
    main()
