#!/usr/bin/env python3
"""tf_geo_union / tf_geo_collect / tf_geo_makeline[_ordered] /
tf_geo_dump / tf_geo_geometryn — aggregate-style geo set ops via table
functions, 2026-12-01.

Fills the missing-aggregate gap pinned by the D2 truth table: SQL-level
ST_Union(geom) cannot exist as a grouped aggregate (variable-length
state), so cursor-input table functions provide dissolve/collect/
trajectory/explode semantics:

    SELECT * FROM TABLE(tf_geo_union(cursor(SELECT geom FROM t)));

OUTPUT-COLUMN LIMIT (pinned 2026-12-01, ExtensionsIR/GeoIR guards):
TF geo output columns are flatbuffer-encoded. ST_*(u) over them is a
CONTROLLED ERROR ("flatbuffer columns ... are not supported") — it
must NOT crash the server. Raw `SELECT u` returns WKT, and
CREATE TABLE mat AS SELECT u materializes a physical geo column that
all ST_* functions accept — that is the supported metric path.

Oracles:
  - union: two overlapping squares -> 1 part, area 7; +disjoint -> 2 parts, area 8
  - collect: NO dissolve (overlap kept): 2 parts, area 8 (vs union's 7)
  - makeline_ordered: sorts by key (LINESTRING (0 0, 2 1, 3 3))
  - dump: MULTIPOLYGON -> one row per member polygon
  - geometryn: nth member or NULL
  - ST_* over TF outputs -> controlled error, server stays alive

Usage: python3 test_tf_geo_union.py --port 6474 --heavysql <path>
"""
import argparse
import subprocess


def run_sql(hs, port, sql, db):
    r = subprocess.run(
        [hs, "-q", "-u", "admin", "-p", "HyperInteractive",
         "--port", str(port), db],
        input=sql + "\n", capture_output=True, text=True, timeout=60)
    out = ((r.stdout or "") + "\n" + (r.stderr or "")).strip()
    lines = [l for l in out.splitlines() if "password" not in l.lower()]
    return "\n".join(lines).strip()


def flatbuffer_err(r):
    return "flatbuffer" in r.lower() and "not supported" in r.lower()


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

    def alive(name="server-alive"):
        r = run_sql(a.heavysql, a.port, "SELECT 1;", a.db)
        probe(name, r.strip() == "1", r[:40])

    # --- Registration smoke: each TF name must RESOLVE before arg checks.
    # Discriminator (learned 2026-12-01): garbage args on a registered name
    # yield "Cannot apply ... Supported form(s)"; an unregistered name
    # yields "No match found for function signature" — e.g. a TF dropped
    # by whitelisted_table_functions[] in TableFunctionsFactory.cpp.
    TFS = ["tf_geo_union", "tf_geo_collect", "tf_geo_makeline",
           "tf_geo_makeline_ordered", "tf_geo_dump", "tf_geo_geometryn"]
    for fn in TFS:
        r = run_sql(a.heavysql, a.port,
                    f"SELECT * FROM TABLE({fn}(1));", a.db)
        probe(f"registered-{fn}", "No match found" not in r, r[:50])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS u_t;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE u_t (geom GEOMETRY(POLYGON,4326), grp INTEGER);", a.db)
    # two overlapping unit squares + one disjoint + one NULL
    run_sql(a.heavysql, a.port,
            "INSERT INTO u_t VALUES "
            "('POLYGON((0 0,2 0,2 2,0 2,0 0))',1),"
            "('POLYGON((1 1,3 1,3 3,1 3,1 1))',1),"
            "('POLYGON((10 10,11 10,11 11,10 11,10 10))',2),"
            "(NULL,2);", a.db)

    # ---- tf_geo_union ----
    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_t))) t(u);", a.db)
    probe("union-all-rows-wkt", r.startswith("MULTIPOLYGON"), r[:50])

    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_t WHERE grp=1))) t(u);", a.db)
    probe("union-overlap-single-polygon",
          r.startswith("POLYGON"), r[:50])

    # ST_* over a TF geo output: controlled codegen error, server stays alive.
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_AsText(u) FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_t))) t(u);", a.db)
    probe("st-over-tf-controlled-error", flatbuffer_err(r), r[:80])
    alive("alive-after-st-error")

    # Materialization path: CTAS converts the flatbuffer output into a
    # physical geo column that all ST_* functions accept.
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS mat_u;", a.db)
    run_sql(a.heavysql, a.port,
        "CREATE TABLE mat_u AS SELECT u FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_t))) x(u);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_NumGeometries(u) FROM mat_u;", a.db)
    probe("union-mat-part-count", r.strip() == "2", r[:40])

    r = run_sql(a.heavysql, a.port,
        "SELECT ST_Area(u,false) FROM mat_u;", a.db)
    try:
        probe("union-mat-total-area", abs(float(r) - 8.0) < 1e-9, r[:30])
    except ValueError:
        probe("union-mat-total-area", False, r[:60])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS mat_u1;", a.db)
    run_sql(a.heavysql, a.port,
        "CREATE TABLE mat_u1 AS SELECT u FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_t WHERE grp=1))) x(u);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_Area(u,false) FROM mat_u1;", a.db)
    try:
        probe("union-overlap-area", abs(float(r) - 7.0) < 1e-9, r[:30])
    except ValueError:
        probe("union-overlap-area", False, r[:60])

    # multipolygon input path
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS u_mp;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE u_mp (geom GEOMETRY(MULTIPOLYGON,4326));", a.db)
    run_sql(a.heavysql, a.port,
            "INSERT INTO u_mp VALUES "
            "('MULTIPOLYGON(((0 0,1 0,1 1,0 1,0 0)),"
            "((0.5 0.5,2 0.5,2 2,0.5 2,0.5 0.5)))');", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_mp))) t(u);", a.db)
    probe("union-multipoly-input-wkt",
          r.startswith("POLYGON") or r.startswith("MULTIPOLYGON"), r[:50])

    # all-null input -> one NULL row
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS u_n;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE u_n (geom GEOMETRY(POLYGON,4326));", a.db)
    run_sql(a.heavysql, a.port, "INSERT INTO u_n VALUES (NULL);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(u) FROM TABLE(tf_geo_union("
        "cursor(SELECT geom FROM u_n))) t(u);", a.db)
    probe("union-all-null-one-null-row", r.strip() == "0", r[:40])

    # literal input
    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_union(cursor("
        "SELECT ST_GeomFromText('POLYGON((0 0,1 0,1 1,0 1,0 0))') g))) t(u);",
        a.db)
    probe("union-literal-input",
          r.startswith("POLYGON") or r.startswith("MULTIPOLYGON"), r[:60])
    alive("alive-after-union")

    # ---- tf_geo_collect: concatenation, NO dissolve ----
    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_collect("
        "cursor(SELECT geom FROM u_t WHERE grp=1))) t(u);", a.db)
    probe("collect-overlap-multipoly-wkt", r.startswith("MULTIPOLYGON"), r[:50])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS mat_c;", a.db)
    run_sql(a.heavysql, a.port,
        "CREATE TABLE mat_c AS SELECT u FROM TABLE(tf_geo_collect("
        "cursor(SELECT geom FROM u_t WHERE grp=1))) x(u);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_NumGeometries(u), ST_Area(u,false) FROM mat_c;", a.db)
    parts = r.split("|")
    ok = (len(parts) == 2 and parts[0].strip() == "2" and
          abs(float(parts[1]) - 8.0) < 1e-9)
    probe("collect-keeps-overlap-2parts-area8", ok, r[:50])

    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(u) FROM TABLE(tf_geo_collect("
        "cursor(SELECT geom FROM u_n))) t(u);", a.db)
    probe("collect-all-null-one-null-row", r.strip() == "0", r[:40])

    # ---- tf_geo_makeline / tf_geo_makeline_ordered ----
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS m_t;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE m_t (pt GEOMETRY(POINT,4326), ord INTEGER);", a.db)
    run_sql(a.heavysql, a.port,
            "INSERT INTO m_t VALUES "
            "('POINT(3 3)',3),('POINT(0 0)',1),('POINT(2 1)',2),(NULL,4);", a.db)

    r = run_sql(a.heavysql, a.port,
        "SELECT u FROM TABLE(tf_geo_makeline_ordered("
        "cursor(SELECT pt, ord FROM m_t))) t(u);", a.db)
    probe("makeline-ordered-sorts",
          r.startswith("LINESTRING (0 0, 2 1, 3 3"), r[:60])

    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(u) FROM TABLE(tf_geo_makeline("
        "cursor(SELECT pt FROM m_t WHERE ord=3))) t(u);", a.db)
    probe("makeline-single-point-null", r.strip() == "0", r[:40])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS mat_l;", a.db)
    run_sql(a.heavysql, a.port,
        "CREATE TABLE mat_l AS SELECT u FROM TABLE(tf_geo_makeline_ordered("
        "cursor(SELECT pt, ord FROM m_t))) x(u);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_Length(u) FROM mat_l;", a.db)
    try:
        import math
        expect = math.sqrt(5) + math.sqrt(2)  # (0,0)->(2,1)->(3,3)
        probe("makeline-length", abs(float(r) - expect) < 1e-9, r[:30])
    except ValueError:
        probe("makeline-length", False, r[:60])

    # ---- tf_geo_dump / tf_geo_geometryn ----
    # u_mp holds one MULTIPOLYGON with 2 overlapping parts (created above)
    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(polys) FROM TABLE(tf_geo_dump("
        "cursor(SELECT geom FROM u_mp))) t(pts,lns,polys);", a.db)
    probe("dump-multipoly-part-count", r.strip() == "2", r[:40])

    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(*) FROM TABLE(tf_geo_dump("
        "cursor(SELECT geom FROM u_t WHERE grp=1))) t(pts,lns,polys);", a.db)
    probe("dump-polygons-passthrough", r.strip() == "2", r[:40])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS mat_d;", a.db)
    run_sql(a.heavysql, a.port,
        "CREATE TABLE mat_d AS SELECT polys FROM TABLE(tf_geo_dump("
        "cursor(SELECT geom FROM u_mp))) x(pts,lns,polys);", a.db)
    r = run_sql(a.heavysql, a.port,
        "SELECT MIN(ST_Area(polys,false)) FROM mat_d;", a.db)
    try:
        probe("dump-mat-member-area", abs(float(r) - 1.0) < 1e-9, r[:30])
    except ValueError:
        probe("dump-mat-member-area", False, r[:60])

    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(polys) FROM TABLE(tf_geo_geometryn("
        "cursor(SELECT geom, 5 FROM u_mp))) t(pts,lns,polys);", a.db)
    probe("geometryn-out-of-range-null", r.strip() == "0", r[:40])

    r = run_sql(a.heavysql, a.port,
        "SELECT pts FROM TABLE(tf_geo_dump("
        "cursor(SELECT pt FROM m_t WHERE ord=1))) t(pts,lns,polys);", a.db)
    probe("dump-point-wkt", r.startswith("POINT"), r[:50])

    # GeoOperator over TF output: same controlled error, no crash.
    r = run_sql(a.heavysql, a.port,
        "SELECT ST_Intersects(polys, ST_GeomFromText("
        "'POLYGON((0 0,10 0,10 10,0 10,0 0))')) FROM TABLE(tf_geo_dump("
        "cursor(SELECT geom FROM u_mp))) t(pts,lns,polys);", a.db)
    probe("geooperator-over-tf-controlled-error", flatbuffer_err(r), r[:80])
    alive("alive-after-all")

    print(f"\n{green}/{total} green")
    return 0 if green == total else 1


if __name__ == "__main__":
    raise SystemExit(main())
