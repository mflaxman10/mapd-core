#!/usr/bin/env python3
"""D5 regression harness: UNION-branch pruning must preserve executable types.

The original D5 attempt made EXPLAIN CALCITE look correct (15 empty branches,
one scan) but dashboard execution failed with:
  Subqueries of a UNION must have the exact same data types.

Therefore this harness deliberately does NOT stop at EXPLAIN. It executes a
backend-choropleth/dashboard-shaped query: bbox predicates, duplicate res
predicates, geometry output, and repeated measure projections.

Usage:
  HEAVYSQL=/path/to/heavysql PORT=6474 python3 test_dggs_d5_union_pruning.py
"""
import os
import re
import subprocess
import sys

HEAVYSQL = os.environ.get("HEAVYSQL", "/data/heavyai/install-render-20261130-d5d6/bin/heavysql")
PORT = os.environ.get("PORT", "6474")
ENV = dict(os.environ)
if os.environ.get("CUDA_STUBS"):
    ENV["LD_LIBRARY_PATH"] = os.environ["CUDA_STUBS"]


def sql(script):
    p = subprocess.run(
        [HEAVYSQL, "-q", "-u", "admin", "-p", "HyperInteractive", "--port", PORT],
        input=script,
        capture_output=True,
        text=True,
        timeout=180,
        env=ENV,
    )
    text = (p.stdout or "") + (p.stderr or "")
    return [l for l in text.splitlines() if l.strip() and not l.startswith("User admin")]


results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f": {detail}" if detail and not ok else ""))


def one_per_line(stmts):
    return "\n".join(s.strip() + ";" for s in stmts) + "\n"


setup = [
    "DROP VIEW IF EXISTS d5repro_dyn",
    "DROP TABLE IF EXISTS d5repro_src",
    "CREATE TABLE d5repro_src (lon DOUBLE, lat DOUBLE, worst_p90 FLOAT, high_risk SMALLINT)",
    "INSERT INTO d5repro_src VALUES (-118.25, 34.18, 2.5, 1)",
    "INSERT INTO d5repro_src VALUES (-118.24, 34.19, 3.5, 0)",
]
sql(one_per_line(setup))

# Same aggregate type pattern as production glendale_bld_h3_dyn: COUNT BIGINT,
# AVG DOUBLE, MAX FLOAT, SUM SMALLINT, plus constructor-computed geometry and
# scalar bounds. Two branches are enough to reproduce the type-layout defect.
view_sql = """CREATE VIEW d5repro_dyn AS SELECT cell_id AS rowid, res, cell_id, n_bld, mean_flame_ft, max_flame_ft, n_extreme, H3_CellToBoundary_POLYGON(cell_id) AS geom, H3_CellXMin(cell_id) AS xmin, H3_CellXMax(cell_id) AS xmax, H3_CellYMin(cell_id) AS ymin, H3_CellYMax(cell_id) AS ymax FROM (SELECT H3_LonLatToCell(lon, lat, 8) AS cell_id, 8 AS res, COUNT(*) AS n_bld, AVG(worst_p90) AS mean_flame_ft, MAX(worst_p90) AS max_flame_ft, SUM(high_risk) AS n_extreme FROM d5repro_src GROUP BY 1 UNION ALL SELECT H3_LonLatToCell(lon, lat, 9) AS cell_id, 9 AS res, COUNT(*) AS n_bld, AVG(worst_p90) AS mean_flame_ft, MAX(worst_p90) AS max_flame_ft, SUM(high_risk) AS n_extreme FROM d5repro_src GROUP BY 1) AS u WHERE cell_id IS NOT NULL"""
created = sql(view_sql + ";\n")
check("fixture view creation", not any("Error" in l or "Exception" in l for l in created), "; ".join(created)[-200:])

# Dashboard-shaped execution query captured from heavydb.INFO during the D5
# regression: bbox predicates + duplicate res predicates + geom/measure output.
dashboard_query = """SELECT d5repro_dyn.geom AS geom, mean_flame_ft AS color, mean_flame_ft AS color_attr, d5repro_dyn.res AS res, d5repro_dyn.n_bld AS n_bld, d5repro_dyn.mean_flame_ft AS mean_flame_ft, d5repro_dyn.max_flame_ft AS max_flame_ft, d5repro_dyn.n_extreme AS n_extreme FROM d5repro_dyn WHERE (d5repro_dyn.xmax >= -119 AND d5repro_dyn.xmin <= -118 AND d5repro_dyn.ymax >= 33 AND d5repro_dyn.ymin <= 35 AND 77=77 AND \"d5repro_dyn\".\"res\" = 9) AND (\"d5repro_dyn\".\"res\" = 9)"""
executed = sql(dashboard_query + ";\n")
type_error = any("Subqueries of a UNION must have the exact same data types" in l for l in executed)
other_error = any("Error" in l or "Exception" in l for l in executed)
check(
    "dashboard-shaped filtered dyn query executes",
    not type_error and not other_error,
    "; ".join(executed)[-240:],
)

counted = sql("SELECT COUNT(*) FROM d5repro_dyn WHERE res = 9;\n")
check(
    "res-filtered aggregate executes",
    counted and counted[0].strip().isdigit() and not any("Error" in l for l in counted),
    "; ".join(counted)[-200:],
)

explain = sql("EXPLAIN CALCITE SELECT COUNT(*) FROM d5repro_dyn WHERE res = 9;\n")
plan = "\n".join(explain)
scans = len(re.findall(r"LogicalTableScan", plan))
# Exact target: only the matching resolution branch remains. LogicalValues may
# or may not remain depending on whether implementation prunes branches or
# eliminates the UNION altogether.
check("nonmatching resolution branches are not scanned", scans == 1, f"scans={scans}\n{plan[:1000]}")

geo_union = sql("SELECT ST_GeomFromText('POINT(0 0)') AS geom UNION ALL SELECT ST_GeomFromText('POINT(1 1)') AS geom;\n")
check(
    "geo UNION still fails loudly",
    any("UNION does not support subqueries with geo-columns" in l for l in geo_union),
    "; ".join(geo_union)[-200:],
)

sql(one_per_line(["DROP VIEW IF EXISTS d5repro_dyn", "DROP TABLE IF EXISTS d5repro_src"]))

print()
npass = sum(1 for _, ok in results if ok)
print(f"RESULT: {npass}/{len(results)} pass")
sys.exit(0 if npass == len(results) else 1)
