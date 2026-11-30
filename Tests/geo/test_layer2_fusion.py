#!/usr/bin/env python3
"""
Layer 2 translator-fusion validation harness.

Proves: ST_XMax/XMin/YMax/YMin over DGGS boundary constructors rewrite to the
constructor-fused bounds UDFs, bit-exactly matching the through-geometry
oracle path (physical table materialization).

Usage: scp to smoke host, run against a fusion-build instance:
  python3 test_layer2_fusion.py [--port PORT] [--heavysql PATH]
  (a bare positional argument is still accepted as the port)
heavysql contract: -q is quiet not query; pipe SQL via stdin with trailing
semicolons; quiet-mode values are line 0.
"""
import argparse
import subprocess
import sys

ap = argparse.ArgumentParser()
ap.add_argument("positional_port", nargs="?", default=None)
ap.add_argument("--port", default=None)
ap.add_argument("--heavysql", default=None)
args = ap.parse_args()

PORT = args.port or args.positional_port or "16274"
HS = args.heavysql
if not HS:
    # Prefer the install recorded by install-geo-literal-package.sh; fall
    # back to the historical layer2v3 path for backward compatibility.
    import os
    for state_file in ("/home/ubuntu/geo-literal-render-install-path",
                       "/home/ubuntu/geo-literal-cpu-final-install-path"):
        try:
            with open(state_file) as f:
                for line in f:
                    if line.startswith("heavysql="):
                        HS = line.strip().split("=", 1)[1]
                        break
        except OSError:
            continue
        if HS:
            break
    if not HS:
        HS = ("/home/ubuntu/install-layer2v3/heavyai-10.1.0dev-20261130-cc448b9a77"
              "-ubuntu22.04-x86_64-render/bin/heavysql")
    if not os.path.exists(HS):
        sys.exit(f"heavysql not found at {HS}; pass --heavysql explicitly")

def sql(query):
    r = subprocess.run(
        [HS, "-q", "-u", "admin", "-p", "HyperInteractive", "--port", PORT, "heavyai"],
        input=query + ";\n", capture_output=True, text=True, timeout=60)
    out = (r.stdout + r.stderr).replace("Password:", "").strip()
    lines = [l.strip() for l in out.splitlines() if l.strip() and "assword" not in l]
    return lines[0] if lines else ""

results = []

def record(name, match, got, want):
    results.append((name, match, got, want))
    print(f"{'PASS' if match else 'FAIL'}: {name}: got={got[:44]} want={want[:44]}")

SYSTEMS = [("H3", "H3_LonLatToCell(-118.25, 34.15, 5)"),
           ("S2", "S2_LonLatToCell(-118.25, 34.15, 13)"),
           ("A5", "A5_LonLatToCell(-118.25, 34.15, 8)")]

# 1. Direct nested fusion fires for all systems and directions
for sysname, cell in SYSTEMS:
    for st, udf in [("ST_XMin", "CellXMin"), ("ST_XMax", "CellXMax"),
                    ("ST_YMin", "CellYMin"), ("ST_YMax", "CellYMax")]:
        fused = sql(f"SELECT {st}({sysname}_CellToBoundary_POLYGON({cell}))")
        direct = sql(f"SELECT {sysname}_{udf}({cell})")
        match = bool(fused) and fused == direct and "rror" not in fused
        record(f"{sysname}-{st}-fused-eq-direct", match, fused, direct)

# 2. Subquery form (view-expansion shape)
cell5 = "H3_LonLatToCell(-118.25, 34.15, 5)"
subq = sql("SELECT ST_XMax(geom) FROM (SELECT H3_CellToBoundary_POLYGON("
           + cell5 + ") AS geom) t")
direct = sql(f"SELECT H3_CellXMax({cell5})")
record("subquery-form-fused", bool(subq) and subq == direct and "rror" not in subq, subq, direct)

# 3. Bit-exactness oracle: materialize constructor polygons physically,
#    compare ST_XMax(physical geom) — the pre-fusion semantic — against fused
sql("DROP TABLE IF EXISTS l2_oracle")
print("setup:", sql("CREATE TABLE l2_oracle (geom GEOMETRY(POLYGON, 4326), cell BIGINT)")[:40])
cells = [f"H3_LonLatToCell({lon}, {lat}, 5)" for lon, lat in
         [(-118.25, 34.15), (-122.4, 37.8), (2.3, 48.9), (139.7, 35.7)]]
for c in cells:
    sql(f"INSERT INTO l2_oracle SELECT H3_CellToBoundary_POLYGON({c}), {c}")
for c in cells:
    phys = sql(f"SELECT ST_XMax(geom) FROM l2_oracle WHERE cell = {c}")
    fused = sql(f"SELECT ST_XMax(H3_CellToBoundary_POLYGON({c}))")
    match = bool(phys) and phys == fused and "rror" not in phys
    record(f"oracle-bitexact-{c[:30]}", match, phys, fused)
sql("DROP TABLE IF EXISTS l2_oracle")

fails = [r for r in results if not r[1]]
print(f"\n{'=' * 50}\nTOTAL: {len(results) - len(fails)}/{len(results)} green")
sys.exit(1 if fails else 0)
