# Generates test cases: for each geometry, the WKB blob plus expected
# decode outputs (coords, bounds, ring sizes, poly ring counts) in one
# binary file the C++ harness can read without any parsing deps.
import struct, random, sys
from shapely.geometry import Point, LineString, Polygon, MultiPoint, MultiLineString, MultiPolygon
from shapely import to_wkb

random.seed(42)

def rr(lo, hi):
    return random.uniform(lo, hi)

def decompose(g):
    """Expected decode: coords(flat xy), bounds, ring_sizes, poly_ring_counts.
    Mirrors what the C++ decoder should emit (XY only here)."""
    coords, ring_sizes, prc = [], [], []
    def pts(seq):
        out = []
        for x, y in seq:
            out += [x, y]
        return out
    if g.is_empty:
        return coords, None, ring_sizes, prc
    t = g.geom_type
    if t == "Point":
        coords = [g.x, g.y]
    elif t == "LineString":
        coords = pts(g.coords); ring_sizes = [len(g.coords)]
    elif t == "Polygon":
        ring_sizes = []
        for ring in [g.exterior, *g.interiors]:
            coords += pts(ring.coords)
            ring_sizes.append(len(ring.coords))
    elif t == "MultiPoint":
        for p in g.geoms: coords += [p.x, p.y]
    elif t == "MultiLineString":
        for line in g.geoms:
            coords += pts(line.coords)
            ring_sizes.append(len(line.coords))
    elif t == "MultiPolygon":
        for poly in g.geoms:
            n = 0
            for ring in [poly.exterior, *poly.interiors]:
                coords += pts(ring.coords)
                ring_sizes.append(len(ring.coords))
                n += 1
            prc.append(n)
    if coords:
        xs = coords[0::2]; ys = coords[1::2]
        bounds = (min(xs), min(ys), max(xs), max(ys))
    else:
        bounds = None
    return coords, bounds, ring_sizes, prc

cases = []
# points
for _ in range(20):
    cases.append(Point(rr(-180, 180), rr(-90, 90)))
# linestrings
for _ in range(20):
    n = random.randint(2, 50)
    cases.append(LineString([(rr(-180, 180), rr(-90, 90)) for _ in range(n)]))
# polygons with/without holes
for _ in range(30):
    cx, cy, r = rr(-100, 100), rr(-50, 50), rr(1, 10)
    import math
    ext = [(cx + r*math.cos(a), cy + r*math.sin(a)) for a in
           [i*2*math.pi/16 for i in range(16)]]
    holes = []
    if random.random() < 0.5:
        r2 = r * 0.4
        holes.append([(cx + r2*math.cos(a), cy + r2*math.sin(a)) for a in
                      [i*2*math.pi/10 for i in range(10)]])
    cases.append(Polygon(ext, holes))
# multis
for _ in range(10):
    cases.append(MultiPoint([(rr(-180, 180), rr(-90, 90)) for _ in range(random.randint(1, 10))]))
for _ in range(10):
    cases.append(MultiLineString([[(rr(-180,180), rr(-90,90)) for _ in range(random.randint(2,8))] for _ in range(random.randint(1,4))]))
for _ in range(15):
    polys = []
    for _ in range(random.randint(1, 4)):
        cx, cy, r = rr(-100, 100), rr(-50, 50), rr(1, 5)
        import math
        polys.append(Polygon([(cx + r*math.cos(a), cy + r*math.sin(a)) for a in
                              [i*2*math.pi/10 for i in range(10)]]))
    cases.append(MultiPolygon(polys))
# edge: empty polygon, single-point linestring-ish
cases.append(Polygon())
cases.append(LineString())

import os
WORK = os.environ.get("WORK", "/tmp/wkbtest")
out = open(f"{WORK}/cases.bin", "wb")
out.write(struct.pack("<I", len(cases)))
for g in cases:
    wkb = to_wkb(g, byte_order=1)  # little-endian
    coords, bounds, ring_sizes, prc = decompose(g)
    out.write(struct.pack("<I", len(wkb)))
    out.write(wkb)
    out.write(struct.pack("<I", len(coords)))
    for c in coords: out.write(struct.pack("<d", c))
    if bounds:
        out.write(struct.pack("<I", 1))
        for b in bounds: out.write(struct.pack("<d", b))
    else:
        out.write(struct.pack("<I", 0))
    out.write(struct.pack("<I", len(ring_sizes)))
    for rs in ring_sizes: out.write(struct.pack("<i", rs))
    out.write(struct.pack("<I", len(prc)))
    for p in prc: out.write(struct.pack("<i", p))
out.close()

# big-endian variants of a few cases — correctness of the swap path
out = open(f"{WORK}/cases_be.bin", "wb")
be_cases = cases[:20]
out.write(struct.pack("<I", len(be_cases)))
for g in be_cases:
    wkb = to_wkb(g, byte_order=0)  # big-endian
    coords, bounds, ring_sizes, prc = decompose(g)
    out.write(struct.pack("<I", len(wkb)))
    out.write(wkb)
    out.write(struct.pack("<I", len(coords)))
    for c in coords: out.write(struct.pack("<d", c))
    if bounds:
        out.write(struct.pack("<I", 1))
        for b in bounds: out.write(struct.pack("<d", b))
    else:
        out.write(struct.pack("<I", 0))
    out.write(struct.pack("<I", len(ring_sizes)))
    for rs in ring_sizes: out.write(struct.pack("<i", rs))
    out.write(struct.pack("<I", len(prc)))
    for p in prc: out.write(struct.pack("<i", p))
out.close()

# benchmark blob: 2000 polygons × 64-point rings
bench = open(f"{WORK}/bench.bin", "wb")
import math
blob = b""
for i in range(2000):
    cx, cy, r = rr(-100, 100), rr(-50, 50), rr(1, 5)
    poly = Polygon([(cx + r*math.cos(a), cy + r*math.sin(a)) for a in
                    [j*2*math.pi/64 for j in range(64)]])
    wkb = to_wkb(poly, byte_order=1)
    blob += struct.pack("<I", len(wkb)) + wkb
bench.write(blob)
bench.close()
print(f"{len(cases)} LE cases, {len(be_cases)} BE cases, bench blob {len(blob)/1e6:.1f}MB")
