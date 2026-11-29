"""Writes the stone textures Examples/sunlit_hall_demo.nxa wears, and the
turf and land Examples/weather_demo.nxa stands on.

    python Examples/textures/make_textures.py

Each stone_*.jpg (1024 square) comes with a stone_*_h.jpg (512 square) beside
it: its height, white the face of the stone and black the deepest mortar, for
gfx3d.relief. Both are made from the same blocks, so a joint in the colour is
a groove in the height.

Every image tiles: the noise is periodic and the blocks wrap, so
gfx3d.use(t, size) can repeat one across a wall without a seam. Seeded, so
the same files come out each time. Needs numpy and Pillow.
"""
import os
import zlib
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
N = 1024          # the colour
NH = 512          # the height


# --- noise ---------------------------------------------------------------------
#
# Value noise on a periodic lattice, smoothed with the quintic fade so its
# cells do not show, sampled at any coordinates in [0, 1): warping the
# coordinates first is what turns blobs into stone-like grain and veins.

def lattice(cells, rng):
    return rng.random((cells, cells))


def sample(g, u, v):
    cells = g.shape[0]
    x, y = u * cells, v * cells
    x0, y0 = np.floor(x), np.floor(y)
    fx, fy = x - x0, y - y0
    fx = fx * fx * fx * (fx * (fx * 6 - 15) + 10)
    fy = fy * fy * fy * (fy * (fy * 6 - 15) + 10)
    i0 = x0.astype(int) % cells
    j0 = y0.astype(int) % cells
    i1, j1 = (i0 + 1) % cells, (j0 + 1) % cells
    a = g[j0, i0] * (1 - fx) + g[j0, i1] * fx
    b = g[j1, i0] * (1 - fx) + g[j1, i1] * fx
    return a * (1 - fy) + b * fy


def fbm(u, v, rng, base, octaves, gain=0.5):
    out = np.zeros_like(u)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += sample(lattice(base * 2 ** o, rng), u, v) * amp
        tot += amp
        amp *= gain
    return out / tot


def grid(n):
    v, u = np.mgrid[0:n, 0:n] / n
    return u, v


# --- blocks --------------------------------------------------------------------

def blocks(u, v, rows, widths, rng, stagger=True):
    """Courses of blocks over the coordinates u, v. Returns (id per pixel, the
    distance to the nearest joint, the height within its course 0..1)."""
    ids = np.zeros(u.shape, dtype=int)
    edge = np.ones(u.shape)
    rise = np.zeros(u.shape)
    row_h = 1.0 / rows
    nid = 0
    for r in range(rows):
        y0 = r * row_h
        ws = []
        while sum(ws) < 1.0:
            ws.append(rng.uniform(*widths))
        ws = np.array(ws) / sum(ws)
        off = rng.uniform(0, 1) if stagger else 0.0
        starts = (np.cumsum(np.concatenate([[0], ws[:-1]])) + off) % 1.0
        in_row = (v >= y0) & (v < y0 + row_h)
        dy = np.minimum(v - y0, y0 + row_h - v)
        for s, w in zip(starts, ws):
            t = (u - s) % 1.0
            mask = in_row & (t < w)
            ids[mask] = nid
            dx = np.minimum(t, w - t)
            edge[mask] = np.minimum(dx * 1.0, dy)[mask]
            rise[mask] = ((v - y0) / row_h)[mask]
            nid += 1
    return ids, edge, rise


# --- one stone -----------------------------------------------------------------

def stone(name, n, rows, widths, base, rng, *, stagger=True, tint=0.10, spread=0.14,
          mortar=0.008, round_=0.08, rough=0.5, strata=0.0, worn=0.0, grime=0.25):
    """Colour at n square and height at NH square, for one kind of stone."""
    seed = zlib.crc32(name.encode())

    def R(k):
        return np.random.default_rng(seed + k)

    def layer(m):
        u, v = grid(m)
        # Joints wander: the coordinates the blocks are cut at are pushed
        # about a little, more at the corners where stone chips.
        wu = (fbm(u, v, R(11), 6, 5) - 0.5) * 0.010
        wv = (fbm(u, v, R(12), 6, 5) - 0.5) * 0.010
        bu, bv = (u + wu) % 1.0, (v + wv) % 1.0
        ids, edge, rise = blocks(bu, bv, rows, widths, R(1))
        # Chips: now and then a small bite out of a block's edge, only there.
        chip = fbm(u, v, R(13), 32, 3)
        e = edge - np.clip((chip - 0.74) * 0.05, 0, 0.006) * (edge < 0.02)
        # The surface noise: broad clouding warped into veins, the grain of
        # the stone, strata along the courses, tool marks, and stains.
        r2 = R(21)
        q = fbm(u, v, r2, 3, 4)
        cloud = fbm((u + 0.35 * q) % 1.0, (v + 0.35 * q) % 1.0, r2, 4, 7)
        grain = fbm(u, v, R(22), 64, 4, 0.6)
        tool = fbm(u, (v * 4.0) % 1.0, R(23), 24, 3)
        wob = fbm(u, v, R(25), 2, 4)
        band = 0.5 + 0.5 * np.sin((v + 0.08 * (wob - 0.5) + 0.02 * cloud) * 2 * np.pi * rows * 3.0)
        q2 = fbm(u, v, R(26), 4, 4)
        stain = np.clip((fbm((u + 0.5 * q2) % 1.0, (v + 0.5 * q2) % 1.0, R(27), 5, 5) - 0.58) / 0.12, 0, 1)
        dark, light = specks(m)
        return u, v, ids, e, rise, cloud, grain, tool, band, stain, dark, light

    def specks(m):
        # Mineral grains a pixel or two across, dark and light: per-pixel
        # noise softened once, so it tiles as the pixel grid does.
        a = R(24).random((N, N))
        b = R(28).random((N, N))
        soft = lambda x: (x + np.roll(x, 1, 0) + np.roll(x, 1, 1) + np.roll(np.roll(x, 1, 0), 1, 1)) / 4
        d = np.clip((soft(a) - 0.80) / 0.06, 0, 1)
        l = np.clip((soft(b) - 0.82) / 0.06, 0, 1)
        if m != N:
            k = N // m
            d = d.reshape(m, k, m, k).mean((1, 3))
            l = l.reshape(m, k, m, k).mean((1, 3))
        return d, l

    def colour():
        u, v, ids, e, rise, cloud, grain, tool, band, stain, dark, light = layer(n)
        k = ids.max() + 1
        br = R(31)
        lum = 1.0 - spread / 2 + br.random(k) * spread
        warm = (br.random(k) - 0.5) * tint
        grey = (br.random(k) > 0.8) * 0.12
        b = np.array(base, dtype=float)
        col = b[None, None, :] * np.stack([1 + warm - grey * 0.3, 1 + warm * 0.3, 1 - warm + grey * 0.2], -1)[ids]
        col *= lum[ids][..., None]
        col *= (0.76 + 0.46 * cloud)[..., None]
        col *= (1 - rough * 0.10 + rough * 0.20 * grain)[..., None]
        col *= (1 - strata * 0.05 + strata * 0.10 * band)[..., None]
        # Iron in the stone: rusty patches, warmer and darker.
        col *= (1 - 0.14 * stain[..., None] * np.array([0.25, 0.75, 1.25]))
        col *= (1 - 0.30 * dark + 0.18 * light)[..., None]
        # Grime: darker toward the joints and the lower part of each block,
        # where water ran and dust settled; the top edge a touch lighter, worn.
        near = np.exp(-np.clip(e, 0, None) / 0.03)
        col *= (1 - grime * 0.45 * near - grime * 0.12 * (1 - rise))[..., None]
        col *= (1 + worn * 0.10 * np.clip(rise - 0.7, 0, 1))[..., None]
        # The rounded edge falls away from the room's light: shaded in the
        # picture too, as a photograph of stone is, so a block keeps its shape
        # where no sun reaches to model it. The lower edge, turned from the
        # sky, darker than the upper.
        bevel = np.clip(e / round_, 0, 1) ** 0.7
        low = np.clip(1 - rise * 2, 0, 1)
        col *= (0.74 + 0.26 * bevel + 0.08 * (1 - bevel) * (1 - low) - 0.06 * (1 - bevel) * low)[..., None]
        # Mortar: recessed, dusty and darker than the stone, grainy.
        mort = b * np.array([0.74, 0.70, 0.65])
        mort = mort[None, None, :] * (0.80 + 0.35 * grain)[..., None] * (0.9 + 0.2 * cloud)[..., None]
        t = np.clip((e - mortar) / 0.003, 0, 1)[..., None]
        col = mort * (1 - t) + col * t
        return np.clip(col, 0, 255).astype(np.uint8)

    def height():
        u, v, ids, e, rise, cloud, grain, tool, band, stain, dark, light = layer(NH)
        k = ids.max() + 1
        hr = R(41)
        # Each face a little proud or sunk of its neighbours, gently domed,
        # dressed with tool marks, pitted; rounded down to the joint.
        face = 0.82 + 0.10 * (hr.random(k)[ids] - 0.5)
        face += 0.12 * (cloud - 0.5) + 0.06 * rough * (grain - 0.5) + 0.05 * (tool - 0.5)
        face -= 0.06 * dark
        face += 0.03 * strata * (band - 0.5)
        face += 0.07 * np.sqrt(np.clip(e / 0.12, 0, 1)) - 0.035
        edge_t = np.clip(e / round_, 0, 1)
        edge_t = np.sqrt(1 - (1 - edge_t) ** 2)
        h = 0.22 + (face - 0.22) * edge_t
        bed = 0.06 + 0.06 * grain
        t = np.clip((e - mortar) / 0.003, 0, 1)
        h = bed * (1 - t) + h * t
        return (np.clip(h, 0, 1) * 255).astype(np.uint8)

    save(name + '.jpg', colour())
    save(name + '_h.jpg', np.repeat(height()[..., None], 3, -1), q=92)


def save(name, arr, q=86):
    Image.fromarray(arr, 'RGB').save(os.path.join(HERE, name), quality=q, optimize=True)
    print('wrote', name, os.path.getsize(os.path.join(HERE, name)), 'bytes')


def iron():
    u, v = grid(512)
    rng = np.random.default_rng(51)
    rust = fbm(u, v, rng, 6, 5)
    streak = fbm((u * 4.0) % 1.0, v, rng, 6, 4)
    pits = fbm(u, v, rng, 64, 3)
    pitted = np.clip((0.40 - pits) / 0.10, 0, 1)
    r = np.clip(rust * 0.7 + streak * 0.5 - 0.35, 0, 1)
    col = np.stack([62 + 90 * r, 52 + 44 * r, 46 + 14 * r], -1) * (0.85 - 0.25 * pitted)[..., None]
    save('iron.jpg', np.clip(col, 0, 255).astype(np.uint8))
    h = np.clip(0.75 - 0.35 * pitted + 0.15 * (r - 0.5), 0, 1)
    save('iron_h.jpg', np.repeat((h * 255).astype(np.uint8)[..., None], 3, -1), q=92)


def grass():
    """Turf with bare earth showing through, and its height: tufts stand up,
    the earth between lies low -- where rain stands first and snow lies."""
    n = 1024
    u, v = grid(n)
    rng = np.random.default_rng(61)
    patch = fbm(u, v, rng, 3, 5)
    q = fbm(u, v, rng, 4, 4)
    earth = np.clip((fbm((u + 0.4 * q) % 1.0, (v + 0.4 * q) % 1.0, rng, 3, 5) - 0.60) / 0.16, 0, 1) * 0.55
    blades = fbm(u, v, rng, 96, 3, 0.65)
    fine = fbm(u, v, rng, 192, 2, 0.6)
    dry = fbm(u, v, rng, 6, 4)
    g = np.stack([70 + 40 * dry, 98 + 30 * patch, 46 + 10 * dry], -1)
    g *= (0.62 + 0.55 * blades * (0.8 + 0.4 * fine))[..., None]
    e = np.stack([104 + 20 * patch, 90 + 12 * patch, 62 + 8 * patch], -1) * (0.85 + 0.3 * fine)[..., None]
    t = earth[..., None] * (1 - 0.6 * blades[..., None])
    col = g * (1 - t) + e * t
    save('grass.jpg', np.clip(col, 0, 255).astype(np.uint8))
    m = 512
    k = n // m
    h = (0.35 + 0.65 * blades * (0.8 + 0.4 * fine)) * (1 - 0.55 * earth)
    h = h.reshape(m, k, m, k).mean((1, 3))
    h = (h - h.min()) / (h.max() - h.min())
    save('grass_h.jpg', np.repeat((h * 255).astype(np.uint8)[..., None], 3, -1), q=92)


def terrain():
    """The weather demo's land, for gfx3d.terrain at 160 m square, y -4 and a
    rise of 14: level ground for the courtyard in the middle, a pond and a
    few dips beside it, a stream's valley running down from the hills, the
    land falling away south and climbing into hills north. Lossless, 257 square."""
    n = 257
    z, x = (np.mgrid[0:n, 0:n] / (n - 1) - 0.5) * 160.0
    rng = np.random.default_rng(71)
    u, v = (x / 160.0 + 0.5) % 1.0, (z / 160.0 + 0.5) % 1.0
    r = np.sqrt(x * x + z * z)
    # Metres above the courtyard. The land falls to the south (+z), where
    # the water leaves it, and climbs into hills to the north and the sides.
    hills = (fbm(u, v, rng, 3, 5) - 0.45) * 7.0
    north = np.clip((-z - 12.0) / 58.0, 0, 1) ** 1.3 * 8.0
    sides = np.clip((np.abs(x) - 34.0) / 40.0, 0, 1) * 4.0
    h = hills * np.clip((r - 16.0) / 14.0, 0, 1) + north + sides - 0.04 * z
    # Small unevenness everywhere off the paving, where puddles gather.
    h += (fbm(u, v, rng, 24, 3) - 0.5) * 0.5 * np.clip((r - 15.0) / 4.0, 0, 1)
    # A stream's valley, winding down from the northern hills past the
    # yard's east side and away south.
    s = 24.0 + 5.0 * np.sin(z / 15.0) - 0.12 * z
    d = np.abs(x - s)
    h -= 1.8 * np.exp(-(d / 5.0) ** 2) * np.clip((r - 14.0) / 8.0, 0, 1)
    # The pond, and a few dips.
    for cx, cz, rad, dep in ((-24.0, 10.0, 7.0, 1.6), (-17.0, -21.0, 3.5, 0.7), (18.0, 20.0, 3.0, 0.6),
                             (-8.0, 22.0, 2.5, 0.45), (26.0, -14.0, 4.0, 0.8)):
        h -= dep * np.exp(-((x - cx) ** 2 + (z - cz) ** 2) / (rad * rad))
    # Level under the courtyard, and kept above the pond there.
    flat = np.clip((r - 15.5) / 5.0, 0, 1)
    flat = flat * flat * (3 - 2 * flat)
    h = h * flat
    g = (h + 4.0) / 14.0
    g = np.clip(np.round(g * 255 + rng.uniform(-0.5, 0.5, g.shape) * (flat > 0)), 0, 255).astype(np.uint8)
    Image.fromarray(np.repeat(g[..., None], 3, -1), 'RGB').save(os.path.join(HERE, 'terrain_h.png'), optimize=True)
    print('wrote terrain_h.png', os.path.getsize(os.path.join(HERE, 'terrain_h.png')), 'bytes')


def main():
    rng = np.random.default_rng(7)
    # Walls: courses of long blocks, warm sandstone with its bedding showing.
    stone('stone_wall', N, 4, (0.28, 0.55), (192, 162, 120), rng, strata=0.6, grime=0.3)
    # Floor: big flagstones, greyer, worn smooth on top.
    stone('stone_floor', N, 2, (0.40, 0.65), (172, 154, 128), rng, tint=0.12, rough=0.3,
          mortar=0.008, round_=0.09, worn=1.0, grime=0.35)
    # Pillars: drums stacked without a stagger, finer limestone.
    stone('stone_pillar', N, 3, (1.0, 1.0), (198, 172, 132), rng, stagger=False, rough=0.3,
          spread=0.08, strata=0.3, grime=0.2)
    # Stair treads: one block per course, heavily worn on the nosing.
    stone('stone_step', N, 2, (0.5, 0.9), (184, 160, 124), rng, rough=0.45, round_=0.10,
          worn=1.0, grime=0.3)
    # Ceiling: darker, rougher, sooty toward the joints.
    stone('stone_ceiling', N, 3, (0.3, 0.6), (150, 128, 100), rng, rough=0.6, spread=0.12,
          grime=0.45)
    iron()
    grass()
    terrain()


if __name__ == '__main__':
    main()
