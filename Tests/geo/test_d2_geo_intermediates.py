#!/usr/bin/env python3
"""D2 variable-length intermediates — measured truth table, 2026-12-01.

The original D2 ledger characterization ("geo cannot flow through
intermediates at all") is substantially STALE after D14: the ABI
normalization lets geo values ride project boundaries generally. This
harness pins the measured truth so future drift is loud.

WORKS (must stay green):
  - geo through multi-node CTE/subquery chains
  - geo ops (ST_Buffer) executed at intermediate boundaries
  - geo as join payload; JOIN ON ST_Equals spatial equality
  - geo in window-function projections
  - GROUP BY on ST_AsText(g) — the equality-grouping workaround

CONTROLLED ERRORS (must error cleanly, server alive):
  - GROUP BY geo column directly: "Group by geometry not supported"
  - DISTINCT geo: same guard
  - ORDER BY geo: "cannot be used in an ORDER BY clause"

MISSING FUNCTIONS (gap, not defect):
  - ST_Union / ST_Collect as grouped aggregates — "No match found".
    Dissolve semantics are available since 2026-12-01 via the cursor
    table function tf_geo_union (see test_tf_geo_union.py); the
    grouped-aggregate syntax itself remains unsupported by design.

Usage: python3 test_d2_geo_intermediates.py --port 16274 --heavysql <path>
"""
import argparse
import subprocess
import sys


def run_sql(hs, port, sql, db):
    r = subprocess.run(
        [hs, "-q", "-u", "admin", "-p", "HyperInteractive",
         "--port", str(port), db],
        input=sql + "\n", capture_output=True, text=True, timeout=30)
    out = ((r.stdout or "") + "\n" + (r.stderr or "")).strip()
    lines = [l for l in out.splitlines() if "password" not in l.lower()]
    return "\n".join(lines).strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--heavysql", required=True)
    ap.add_argument("--db", default="heavyai")
    a = ap.parse_args()

    green = total = 0

    def probe(name, ok, detail=""):
        nonlocal green, total
        total += 1
        print(("PASS" if ok else "FAIL") + f": {name} {detail}")
        if ok:
            green += 1

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d2t;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE d2t (lon DOUBLE, lat DOUBLE);", a.db)
    run_sql(a.heavysql, a.port,
            "INSERT INTO d2t VALUES (-118.25,34.15),(-118.26,34.16),(-118.25,34.15);", a.db)

    # --- capability A: geo through intermediates (post-D14 works) ---
    r = run_sql(a.heavysql, a.port,
        "WITH a AS (SELECT ST_Point(lon,lat) g FROM d2t), "
        "b AS (SELECT g FROM a), c AS (SELECT ST_AsText(g) w FROM b) "
        "SELECT w FROM c LIMIT 1;", a.db)
    probe("d2-cte-chain", r.startswith("POINT (-118.25 34.15"), r[:50])

    r = run_sql(a.heavysql, a.port,
        "WITH a AS (SELECT ST_Point(lon,lat) g FROM d2t), "
        "b AS (SELECT ST_Buffer(g, 0.01) bg FROM a) "
        "SELECT ST_AsText(bg) FROM b LIMIT 1;", a.db)
    probe("d2-geos-op-at-boundary", r.startswith("MULTIPOLYGON"), r[:40])

    # --- capability B partials (work today) ---
    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(*) FROM (SELECT ST_Point(lon,lat) g FROM d2t) a "
        "JOIN (SELECT ST_Point(lon,lat) g FROM d2t) b ON ST_Equals(a.g, b.g);", a.db)
    probe("d2-join-on-spatial-equality", r.strip() == "5", r[:30])

    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(a.g) FROM (SELECT ST_Point(lon,lat) g, lat FROM d2t) a "
        "JOIN (SELECT lat FROM d2t) b ON a.lat=b.lat LIMIT 1;", a.db)
    probe("d2-geo-as-join-payload", r.startswith("POINT"), r[:40])

    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(g), ROW_NUMBER() OVER (ORDER BY lat) "
        "FROM (SELECT ST_Point(lon,lat) g, lat FROM d2t) s LIMIT 1;", a.db)
    probe("d2-geo-in-window-projection", "|" in r and r.startswith("POINT"), r[:45])

    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(g), COUNT(*) FROM (SELECT ST_Point(lon,lat) g FROM d2t) s "
        "GROUP BY ST_AsText(g) ORDER BY 2 DESC LIMIT 1;", a.db)
    probe("d2-groupby-text-workaround", r.strip().endswith("|2"), r[:50])

    # --- controlled errors (deliberate guards, must stay graceful) ---
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(g), COUNT(*) FROM (SELECT ST_Point(lon,lat) g FROM d2t) s "
        "GROUP BY g;", a.db)
    probe("d2-groupby-geo-controlled", "Group by geometry not supported" in r, r[:60])

    r = run_sql(a.heavysql, a.port,
        "SELECT DISTINCT g FROM (SELECT ST_Point(lon,lat) g FROM d2t) s;", a.db)
    probe("d2-distinct-geo-controlled", "geometry not supported" in r.lower(), r[:60])

    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(g) FROM (SELECT ST_Point(lon,lat) g FROM d2t) s "
        "ORDER BY g LIMIT 1;", a.db)
    probe("d2-orderby-geo-controlled",
          "cannot be used in an ORDER BY" in r or "ORDER BY" in r.upper() and "geometry" in r.lower(),
          r[:60])

    # --- capability C: aggregates missing (documented gap) ---
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(ST_Union(g)) FROM (SELECT ST_Point(lon,lat) g FROM d2t) s;", a.db)
    probe("d2-stunion-agg-missing-documented", "No match found" in r, r[:60])

    # server liveness
    r = run_sql(a.heavysql, a.port, "SELECT 1;", a.db)
    probe("d2-server-alive", r.strip() == "1", r[:20])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d2t;", a.db)
    print()
    print("=" * 50)
    print(f"TOTAL: {green}/{total} green")
    sys.exit(0 if green == total else 1)


if __name__ == "__main__":
    main()
