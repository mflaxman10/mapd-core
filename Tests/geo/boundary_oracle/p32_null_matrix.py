#!/usr/bin/env python3
"""Phase 3.2 NULL/EMPTY conformance matrix — behavior capture.

Captures CURRENT heavydb behavior for NULL, EMPTY, and degenerate geo
inputs across function families, on a live instance. Emits CSV
key,status,value matching boundary_oracle conventions — compare.py can
diff captures taken before/after semantics fixes.

Matrix dimensions:
  input class:  literal-null | column-null | empty-wkt | degenerate
  families:     accessors | predicates | distance | constructors |
                aggregates | tf-produced (flatbuffer, needs 3.1 build)
Plus internal-consistency invariants (oracle-independent):
  contains=>intersects, intersects<=>NOT disjoint, within(a,b)<=>contains(b,a),
  equals symmetric, disjoint symmetric.

Usage: p32_null_matrix.py --heavysql <path> --port 16274 [--db heavyai]
"""

import argparse
import csv
import subprocess
import sys


def run_sql(hs, port, db, sql, timeout=60):
    try:
        r = subprocess.run([hs, "-u", "admin", "-p", "HyperInteractive",
                            "--port", str(port), db],
                           input=sql + "\n", capture_output=True, text=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        return "timeout", ""
    out = (r.stdout or "").strip()
    err = (r.stderr or "").strip()
    lines = [l for l in out.splitlines()
             if not l.startswith(("User admin", "Thrift:", "Cannot connect"))]
    val = "\n".join(lines).strip()
    if "Failed to open transport" in out + err or "Connection refused" in out + err:
        return "server-down", ""
    if not val and err:
        return "error", err.splitlines()[-1][:200]
    # heavysql errors come back on stdout typically as Exception/Error lines
    if val and any(s in val for s in ("Exception", "Error", "error:",
                                      "Could not", "Failed")):
        return "error", val.splitlines()[-1][:200]
    if not val:
        return "empty", ""
    # quiet off => header row present; take last line as value row
    vlines = val.splitlines()
    if len(vlines) > 1:
        val = vlines[-1]
    return "ok", val


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--heavysql", required=True)
    ap.add_argument("--port", type=int, default=16274)
    ap.add_argument("--db", default="heavyai")
    ap.add_argument("--out", default="p32_null_matrix.csv")
    a = ap.parse_args()

    rows = []

    def probe(key, sql):
        st, val = run_sql(a.heavysql, a.port, a.db, sql)
        rows.append((key, st, val))
        print(f"{st:12} {key:52} {val[:70]}", flush=True)

    # ---------- fixtures: NULL-bearing geo columns ----------
    for sql in [
        "DROP TABLE IF EXISTS p32_null;",
        "CREATE TABLE p32_null (g GEOMETRY(POLYGON,4326), p GEOMETRY(POINT,4326), i INTEGER);",
        "INSERT INTO p32_null VALUES "
        "('POLYGON((0 0,10 0,10 10,0 10,0 0))','POINT(1 1)',1),"
        "(NULL,NULL,2),"
        "('POLYGON((0 0,4 0,4 4,0 4,0 0))','POINT(2 2)',3);",
    ]:
        st, val = run_sql(a.heavysql, a.port, a.db, sql)
        if st not in ("ok", "empty"):
            print(f"FIXTURE {st}: {sql[:60]} -> {val[:80]}")

    SQ = "SELECT {e} FROM p32_null WHERE i=2;"   # null row only
    SQV = "SELECT {e} FROM p32_null WHERE i=1;"  # valid row only
    AGG = "SELECT {e} FROM p32_null;"            # all rows incl null

    # ---------- 1. accessor family over NULL column row ----------
    accessors = [
        ("x_pt", "ST_X(p)"), ("y_pt", "ST_Y(p)"),
        ("area", "ST_Area(g)"), ("perimeter", "ST_Perimeter(g)"),
        ("npoints", "ST_NPoints(g)"), ("nrings", "ST_NRings(g)"),
        ("numgeoms", "ST_NumGeometries(g)"),
        ("xmin", "ST_XMin(g)"), ("ymax", "ST_YMax(g)"),
        ("centroid", "ST_Centroid(g)"),
        ("startpoint", "ST_StartPoint(g)"),
        ("pointn1", "ST_PointN(g,1)"),
    ]
    for k, e in accessors:
        probe(f"colnull.accessor.{k}", SQ.format(e=e))

    # ---------- 2. predicate family over NULL column row ----------
    preds = [
        ("contains", "ST_Contains(g, ST_GeomFromText('POINT(1 1)', 4326))"),
        ("intersects", "ST_Intersects(g, ST_GeomFromText('POINT(1 1)', 4326))"),
        ("within", "ST_Within(g, ST_GeomFromText('POLYGON((0 0,1 0,1 1,0 1,0 0))', 4326))"),
        ("disjoint", "ST_Disjoint(g, ST_GeomFromText('POINT(99 99)', 4326))"),
        ("equals", "ST_Equals(g, ST_GeomFromText('POINT(1 1)', 4326))"),
        ("distance", "ST_Distance(g, ST_GeomFromText('POINT(1 1)', 4326))"),
        ("dwithin", "ST_DWithin(g, ST_GeomFromText('POINT(1 1)', 4326), 5.0)"),
    ]
    for k, e in preds:
        probe(f"colnull.pred.{k}", SQ.format(e=e))

    # ---------- 3. NULL on RHS (column vs literal ordering) ----------
    probe("colnull.pred.contains_rhs",
          SQ.format(e="ST_Contains(ST_GeomFromText('POINT(1 1)', 4326), g)"))

    # ---------- 4. null rows inside aggregates / multi-row ----------
    probe("aggnull.area_in_group", AGG.format(e="ST_Area(g)"))
    probe("aggnull.count_rows", AGG.format(e="COUNT(*)"))
    probe("colnull.is_null_flag", SQ.format(e="g IS NULL"))
    probe("colval.is_null_flag", SQV.format(e="g IS NULL"))
    probe("aggnull.contains_group",
          AGG.format(e="ST_Contains(g, ST_GeomFromText('POINT(1 1)', 4326))"))

    # ---------- 5. NULL literal argument forms ----------
    probe("litnull.astext_direct", "SELECT ST_AsText(NULL);")
    probe("litnull.cast_astext", "SELECT ST_AsText(CAST(NULL AS GEOMETRY));")
    probe("litnull.geomfromtext_null", "SELECT ST_GeomFromText(NULL);")
    probe("litnull.area_cast", "SELECT ST_Area(CAST(NULL AS GEOMETRY));")
    probe("litnull.contains_cast",
          "SELECT ST_Contains(CAST(NULL AS GEOMETRY), "
          "ST_GeomFromText('POINT(1 1)', 4326));")

    # ---------- 6. EMPTY geometry inputs (capability gap doc) ----------
    for wkt in ["POINT EMPTY", "POLYGON EMPTY", "LINESTRING EMPTY",
                "MULTIPOLYGON EMPTY"]:
        k = wkt.lower().replace(" ", "_")
        probe(f"empty.parse.{k}",
              f"SELECT ST_Area(ST_GeomFromText('{wkt}'));")
    probe("empty.wkt_roundtrip",
          "SELECT ST_AsText(ST_GeomFromText('POLYGON EMPTY'));")

    # ---------- 7. degenerate/garbage constructor outputs ----------
    probe("degen.buffer_null_col",
          SQ.format(e="ST_Area(ST_Buffer(g, 1.0))"))
    probe("degen.buffer_zero_area",
          "SELECT ST_Area(ST_Buffer(ST_GeomFromText('POINT(1 1)', 4326), 0));")
    probe("degen.intersection_disjoint",
          "SELECT ST_Area(ST_Intersection(ST_GeomFromText("
          "'POLYGON((0 0,1 0,1 1,0 1,0 0))'), ST_GeomFromText("
          "'POLYGON((5 5,6 5,6 6,5 6,5 5))')));")
    probe("degen.nan_coord_dist",
          "SELECT ST_Distance(ST_GeomFromText('POINT(NaN 0)'),"
          " ST_GeomFromText('POINT(0 0)'));")
    probe("degen.unclosed_ring_area",
          "SELECT ST_Area(ST_GeomFromText('POLYGON((0 0,10 0,10 10,0 10))'));")

    # ---------- 8. constructor/transform over NULL ----------
    probe("ctornull.transform", SQ.format(e="ST_Transform(p, 900913)"))
    probe("ctornull.setsrid", SQ.format(e="ST_SetSRID(g, 3857)"))
    probe("ctornull.buffer", SQ.format(e="ST_Buffer(g, 1.0)"))
    probe("ctornull.intersection",
          SQ.format(e="ST_Intersection(g, ST_GeomFromText("
          "'POLYGON((0 0,1 0,1 1,0 1,0 0))'))"))

    # ---------- 9. internal-consistency invariants (oracle-independent) ----------
    # For pairs where boundary semantics are contested, assert engine
    # self-consistency rather than a particular answer.
    pairs = {
        "pip.on_edge": ("POLYGON((0 0,10 0,10 10,0 10,0 0))", "POINT(5 0)"),
        "hole.on_hole_edge": ("POLYGON((0 0,10 0,10 10,0 10,0 0),"
                              "(2 2,8 2,8 8,2 8,2 2))", "POINT(4 8)"),
        "hole.on_hole_vertex": ("POLYGON((0 0,10 0,10 10,0 10,0 0),"
                                "(2 2,8 2,8 8,2 8,2 2))", "POINT(2 2)"),
        "pp.identical": ("POLYGON((0 0,4 0,4 4,0 4,0 0))",
                         "POLYGON((0 0,4 0,4 4,0 4,0 0))"),
        "deg.point_ring": ("POLYGON((3 3,3 3,3 3,3 3))", "POINT(3 3)"),
    }
    inv_results = {}
    for cid, (aw, bw) in pairs.items():
        ga = f"ST_GeomFromText('{aw}', 4326)"
        gb = f"ST_GeomFromText('{bw}', 4326)"
        d = {}
        for op, sql in [
            ("contains", f"ST_Contains({ga}, {gb})"),
            ("intersects", f"ST_Intersects({ga}, {gb})"),
            ("disjoint", f"ST_Disjoint({ga}, {gb})"),
            ("within_ba", f"ST_Within({gb}, {ga})"),
            ("equals_ab", f"ST_Equals({ga}, {gb})"),
            ("equals_ba", f"ST_Equals({gb}, {ga})"),
            ("contains_ba", f"ST_Contains({gb}, {ga})"),
        ]:
            st, val = run_sql(a.heavysql, a.port, a.db, f"SELECT {sql};")
            d[op] = (st, val)
            rows.append((f"inv.{cid}.{op}", st, val))
        inv_results[cid] = d

    def b(t):
        return t[1].strip().lower() in ("true", "t", "1")

    # invariant checks
    checks = []
    for cid, d in inv_results.items():
        if all(t[0] == "ok" for t in d.values()):
            checks.append((f"{cid}:contains=>intersects",
                           not (b(d["contains"]) and not b(d["intersects"]))))
            checks.append((f"{cid}:intersects<=>NOT disjoint",
                           b(d["intersects"]) == (not b(d["disjoint"]))))
            checks.append((f"{cid}:within(b,a)<=>contains(a,b)",
                           b(d["within_ba"]) == b(d["contains"])))
            checks.append((f"{cid}:equals symmetric",
                           b(d["equals_ab"]) == b(d["equals_ba"])))
    print("\n== internal-consistency invariants ==")
    for k, ok in checks:
        print(f"{'PASS' if ok else 'FAIL':5} {k}")

    # known server-fatal: GEOMETRYCOLLECTION EMPTY -> UNREACHABLE at
    # RelAlgTranslatorGeo.cpp:260 (SIGABRT). Probe LAST, isolated.
    probe("empty.parse.geometrycollection_empty_FATAL",
          "SELECT ST_Area(ST_GeomFromText('GEOMETRYCOLLECTION EMPTY'));")

    with open(a.out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["key", "status", "value"])
        w.writerows(rows)
    print(f"\nwrote {a.out} ({len(rows)} probes)")
    fails = [k for k, ok in checks if not ok]
    print(f"invariant violations: {len(fails)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
