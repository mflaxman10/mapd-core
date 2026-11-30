#!/usr/bin/env python3
"""
D3 regression harness: constructor-in-groupby must work or fail cleanly.

Historical trap: placing *_CellToBoundary_POLYGON inside the same query level
as the aggregation crashed the planner — the mandatory double-nesting idiom
exists because of it. The D14 ABI normalization fixed constructor lowering in
kernels as a side effect; this harness pins the corrected behavior so it can
never silently regress:

  1. constructor over scalar group key in projection: correct results
     (bit-comparable to the double-nested control);
  2. nested GEOS constructors over DGGS constructors in groupby: correct;
  3. grouping BY geometry directly: controlled error, server alive;
  4. the double-nested idiom: unchanged correct results.

Usage:
  python3 test_d3_constructor_groupby.py [--port PORT] [--heavysql PATH]
"""
import argparse
import subprocess
import sys

ap = argparse.ArgumentParser()
ap.add_argument("--port", default="16274")
ap.add_argument("--heavysql", required=True)
args = ap.parse_args()

HS = args.heavysql
PORT = args.port

def sql(query, timeout=30):
    r = subprocess.run(
        [HS, "-q", "-u", "admin", "-p", "HyperInteractive", "--port", PORT, "heavyai"],
        input=query + ";\n", capture_output=True, text=True, timeout=timeout)
    out = (r.stdout + r.stderr).replace("Password:", "").strip()
    lines = [l.strip() for l in out.splitlines() if l.strip() and "assword" not in l]
    return lines

def alive():
    try:
        return sql("SELECT 1", timeout=8)[0] == "1"
    except Exception:
        return False

results = []

def record(name, ok, detail=""):
    results.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'}: {name} {detail[:90]}")

if not alive():
    sys.exit("FATAL: instance not answering SELECT 1")

# Fixture
for stmt in [
    "DROP TABLE IF EXISTS d3_probe",
    "CREATE TABLE d3_probe (lon DOUBLE, lat DOUBLE)",
    "INSERT INTO d3_probe VALUES (-118.25, 34.15)",
    "INSERT INTO d3_probe VALUES (-118.26, 34.16)",
    "INSERT INTO d3_probe VALUES (-118.25, 34.15)",
]:
    sql(stmt)

CELL_EXPR = "H3_LonLatToCell(lon, lat, 8)"

# 1. Constructor over scalar group key — the historical crash shape.
inline = sql(
    f"SELECT ST_AsText(H3_CellToBoundary_POLYGON({CELL_EXPR})), COUNT(*) "
    f"FROM d3_probe GROUP BY {CELL_EXPR} ORDER BY 2 DESC")
record("ctor-over-grouped-cell-executes",
       len(inline) >= 2 and inline[0].startswith("POLYGON") and alive(),
       "|".join(inline)[:90])

# 2. Bit-comparable with the double-nested control idiom.
nested = sql(
    "SELECT ST_AsText(H3_CellToBoundary_POLYGON(cell)), n FROM ("
    f"SELECT {CELL_EXPR} AS cell, COUNT(*) AS n FROM d3_probe GROUP BY 1"
    ") t ORDER BY 2 DESC")
record("inline-matches-double-nested-control",
       len(inline) >= 2 and len(nested) >= 2
       and sorted(l.split("|")[0] for l in inline if l.startswith("POLYGON"))
           == sorted(l.split("|")[0] for l in nested if l.startswith("POLYGON")),
       f"inline-rows={len(inline)} nested-rows={len(nested)}")

# 3. Correct group cardinalities (2 rows in one cell, 1 in the other).
counts = sorted(l.split("|")[-1] for l in inline if l.startswith("POLYGON"))
record("group-cardinalities-correct", counts == ["1", "2"], str(counts))

# 4. Nested GEOS constructor over DGGS constructor in groupby.
geos = sql(
    f"SELECT ST_AsText(ST_Centroid(H3_CellToBoundary_POLYGON({CELL_EXPR}))), COUNT(*) "
    f"FROM d3_probe GROUP BY {CELL_EXPR}")
record("nested-geos-ctor-in-groupby",
       len(geos) >= 2 and all(l.startswith("POINT") for l in geos) and alive(),
       "|".join(geos)[:90])

# 5. Grouping BY geometry directly must error cleanly, never crash.
gb_err = sql("SELECT COUNT(*) FROM d3_probe GROUP BY "
             f"H3_CellToBoundary_POLYGON({CELL_EXPR})")
err_text = " ".join(gb_err)
record("groupby-geometry-controlled-error",
       "not supported" in err_text.lower() or "error" in err_text.lower(),
       err_text[:90])
record("server-alive-after-groupby-geometry", alive())

# 6. Constructor in outer-level groupby over subquery.
outer = sql(
    "SELECT cell, ST_AsText(H3_CellToBoundary_POLYGON(cell)) FROM ("
    f"SELECT {CELL_EXPR} AS cell FROM d3_probe GROUP BY 1) t GROUP BY cell")
record("ctor-in-outer-groupby",
       len(outer) >= 2 and "POLYGON" in outer[0] and alive(),
       "|".join(outer)[:90])

sql("DROP TABLE IF EXISTS d3_probe")

fails = [r for r in results if not r[1]]
print(f"\n{'=' * 50}\nTOTAL: {len(results) - len(fails)}/{len(results)} green")
sys.exit(1 if fails else 0)
