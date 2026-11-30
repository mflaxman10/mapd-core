#!/usr/bin/env python3
"""DGGS dyn-view bounds-function test matrix — red/green harness for the
'Could not bind ST_XMax_Bounds(GEOMETRY...)' production failure.

Usage: point HEAVYSQL + PORT at any heavydb instance and run.
  HEAVYSQL=/path/heavysql PORT=6274 python3 dggs_bounds_matrix.py

DEFINITIVE FINDING 2026-11-30 (fixed binary 5cb5b843cc vs prod unfixed):
  The RelAlgTranslatorGeo bounds-guard fix is NEUTRAL but INEFFECTIVE.
  heavydb geo scalar functions architecturally require physical column
  encoding parts (TINYINT[] compressed coords + size metadata); computed
  geometry expressions (DGGS cell constructors behind views) supply only
  a bare GEOMETRY value. The pre-fix error tries the _Bounds UDF family,
  the post-fix error tries the coords UDF family — NEITHER can bind a
  computed expression. The frontend `_dyn` bbox-skip convention remains
  the correct production mechanism. A real fix needs UDFs over
  materialized geometry values or constructor-aware bounds pushdown —
  a much deeper architectural change.

Matrix results on the fixed binary: all four funcs fail over dyn views
(error family changed only), physical-column controls all pass (the fix
is safe/neutral: direct, passthrough view, WHERE-predicate shapes).
"""
import os, subprocess, sys

HEAVYSQL = os.environ.get("HEAVYSQL", "/data/heavyai/install-render-20261128-geocat/bin/heavysql")
PORT = os.environ.get("PORT", "6274")
ENV = dict(os.environ)
if os.environ.get("CUDA_STUBS"):
    ENV["LD_LIBRARY_PATH"] = os.environ["CUDA_STUBS"]

def sql(q):
    p = subprocess.run([HEAVYSQL, "-p", "HyperInteractive", "-u", "admin", "--port", PORT],
                       input=q, capture_output=True, text=True, timeout=180, env=ENV)
    return [l for l in (p.stdout + p.stderr).splitlines() if l.strip() and not l.startswith("User admin")]

results = []
def check(name, ok, detail=""):
    results.append((name, ok))
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f": {detail}" if detail and not ok else ""))

# NOTE: heavysql splits input on newlines, not semicolons — one statement per line.
for stmt in [
    "DROP VIEW IF EXISTS bm_dyn",
    "DROP TABLE IF EXISTS bm_pts",
    "DROP TABLE IF EXISTS bm_geo",
    "CREATE TABLE bm_pts (lon DOUBLE, lat DOUBLE)",
    "INSERT INTO bm_pts VALUES (-118.25, 34.15)",
    "INSERT INTO bm_pts VALUES (-118.30, 34.20)",
    "INSERT INTO bm_pts VALUES (-118.22, 34.10)",
]:
    sql(stmt + ";")

sql("""CREATE VIEW bm_dyn AS
SELECT cell_id AS rowid, res, cell_id, n, H3_CellToBoundary_POLYGON(cell_id) AS geom
FROM (
  SELECT H3_LonLatToCell(lon, lat, 5) AS cell_id, 5 AS res, COUNT(*) AS n FROM bm_pts GROUP BY 1
  UNION ALL
  SELECT H3_LonLatToCell(lon, lat, 8) AS cell_id, 8 AS res, COUNT(*) AS n FROM bm_pts GROUP BY 1
) u WHERE cell_id IS NOT NULL;""")

# --- the production failure shape: four bounds funcs over dyn-view geom.
# expectation depends on the binary: UNFIXED errors naming _Bounds UDFs;
# the 5cb5b843c fix errors naming coords UDFs. neither binds today — a
# PASS here means the architectural fix exists, which it does not yet.
for fn in ("ST_XMin", "ST_YMin", "ST_XMax", "ST_YMax"):
    r = sql(f"SELECT {fn}(geom) FROM bm_dyn WHERE res = 5 LIMIT 2;")
    bound = not any("Could not bind" in l or "Error" in l for l in r)
    check(f"{fn} over dyn-view geom (architectural — expected FAIL today)", bound,
          "; ".join(r)[-150:] if not bound else "")

# --- neutrality controls: physical geo columns must always work.
sql("CREATE TABLE bm_geo (g POLYGON);")
sql("INSERT INTO bm_geo VALUES ('POLYGON((-118.3 34.1, -118.2 34.1, -118.2 34.2, -118.3 34.2, -118.3 34.1))');")
r = sql("SELECT ST_XMax(g) FROM bm_geo;")
check("physical-column ST_XMax", any(l.strip() == "-118.2" for l in r), "; ".join(r)[-150:])
sql("DROP VIEW IF EXISTS bm_pt;")
sql("CREATE VIEW bm_pt AS SELECT g AS geom FROM bm_geo;")
r = sql("SELECT ST_XMax(geom) FROM bm_pt;")
check("passthrough-view physical ST_XMax", any(l.strip() == "-118.2" for l in r), "; ".join(r)[-150:])
r = sql("SELECT count(*) FROM bm_geo WHERE ST_XMax(g) < -118.0;")
check("physical bounds inside WHERE", any(l.strip().isdigit() and int(l.strip()) >= 1 for l in r), "; ".join(r)[-150:])

for stmt in ["DROP VIEW IF EXISTS bm_dyn", "DROP VIEW IF EXISTS bm_pt",
             "DROP TABLE IF EXISTS bm_pts", "DROP TABLE IF EXISTS bm_geo"]:
    sql(stmt + ";")

print()
npass = sum(1 for _, ok in results if ok)
print(f"RESULT: {npass}/{len(results)} pass — controls must be 3/3; dyn-view funcs fail until the architectural fix exists")
