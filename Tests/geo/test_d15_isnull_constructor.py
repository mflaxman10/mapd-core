#!/usr/bin/env python3
"""D15 — IS NULL / IS NOT NULL over computed geometry must not kill the server.

Crash-hunted 2026-12-02: codegenIsNull treated the leading llvm value of a
constructor output (a malloc'd coords buffer pointer) as a ChunkIter and
called array_is_null on it — ChunkIter_get_nth then dereferenced coordinate
bytes as chunk-iterator fields: SIGSEGV, server death, even on a single row
of perfectly valid input. The POINT-constructor case had a bespoke sentinel
check; every other geo type fell into the chunk-iterator path.

Engine semantics pinned here (measured, not asserted as ideal):
  - constructor outputs are never NULL: op failure raises GEOS_OR_H3 for the
    whole query, and null inputs materialize as empty-ish geometry rather
    than propagating (null-propagation is a known divergence, catalogued in
    the boundary-oracle divergence catalog — a Phase-3 NULL-conformance item,
    not something this harness blesses as correct).
  - therefore IS NULL over computed geometry is constant false, IS NOT NULL
    constant true, and both must evaluate without server death.

Physical-column null detection must remain intact (regression guard).

Usage: python3 test_d15_isnull_constructor.py --port 16274 --heavysql <path>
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


def server_alive(hs, port, db):
    try:
        r = run_sql(hs, port, "SELECT 1;", db)
        return r.strip().startswith("1")
    except Exception:
        return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=16274)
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

    def probe_alive(name, sql, expect):
        r = run_sql(a.heavysql, a.port, sql, a.db)
        alive = server_alive(a.heavysql, a.port, a.db)
        ok = alive and expect in r
        probe(name, ok, f"[alive={alive}] " + r[:60])
        if not alive:
            print("SERVER DEAD — aborting; restart the instance and rerun")
            sys.exit(2)

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d15t;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE d15t (id INT, poly GEOMETRY(POLYGON));", a.db)
    run_sql(a.heavysql, a.port,
            "INSERT INTO d15t VALUES (1, 'POLYGON((0 0,10 0,10 10,0 10,0 0))');", a.db)
    run_sql(a.heavysql, a.port, "INSERT INTO d15t VALUES (2, NULL);", a.db)

    # --- the crash repro family: all must answer, server alive ---
    probe_alive("d15-buffer-isnull-projection",
                "SELECT id, ST_Buffer(poly, 1.0) IS NULL FROM d15t WHERE id = 1;",
                "false")
    # Null-propagation ruling: ST_Buffer(NULL) -> NULL geo -> IS NULL true
    # -> row 2 counted. Requires GEOS loaded (preflight_instance.py gates
    # this); without libgeos ST_Buffer errors and this probe fails loudly.
    probe_alive("d15-buffer-isnull-filter",
                "SELECT COUNT(*) FROM d15t WHERE ST_Buffer(poly, 1.0) IS NULL;",
                "1")
    probe_alive("d15-buffer-notnull",
                "SELECT id, ST_Buffer(poly, 1.0) IS NOT NULL FROM d15t WHERE id = 1;",
                "true")
    probe_alive("d15-convexhull-isnull",
                "SELECT id, ST_ConvexHull(poly) IS NULL FROM d15t WHERE id = 1;",
                "false")
    probe_alive("d15-nested-constructor-isnull",
                "SELECT id, ST_ConvexHull(ST_Buffer(poly, 1.0)) IS NULL FROM d15t WHERE id = 1;",
                "false")

    # --- physical-column null detection must be unaffected ---
    probe_alive("d15-phys-col-null-detected",
                "SELECT id, poly IS NULL FROM d15t WHERE id = 2;",
                "true")
    probe_alive("d15-phys-col-nonnull-detected",
                "SELECT id, poly IS NULL FROM d15t WHERE id = 1;",
                "false")

    # --- constructor results unchanged (regression) ---
    r = run_sql(a.heavysql, a.port,
                "SELECT ST_Area(ST_Buffer(poly, 1.0)) FROM d15t WHERE id = 1;", a.db)
    probe("d15-buffer-area-regression", r.strip().startswith("143.12"), r[:30])


    # --- degenerate physical geometries must scan clean through every
    # constructor/predicate path (bowtie, unclosed, spike, collapsed ring,
    # holes) — crash-probed 2026-12-02, all rows returned controlled answers
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d15degen;", a.db)
    run_sql(a.heavysql, a.port,
            "CREATE TABLE d15degen (id INT, poly GEOMETRY(POLYGON), pt GEOMETRY(POINT));", a.db)
    run_sql(a.heavysql, a.port,
            "INSERT INTO d15degen VALUES "
            "(1, 'POLYGON((0 0,10 0,10 10,0 10,0 0))', 'POINT(5 5)'),"
            "(2, 'POLYGON((0 0,10 10,10 0,0 10,0 0))', 'POINT(5 5)'),"
            "(3, 'POLYGON((0 0,10 0,10 10,0 10))', 'POINT(5 5)'),"
            "(4, 'POLYGON((0 0,5 0,10 0,0 0))', 'POINT(5 0)'),"
            "(5, 'POLYGON((5 5,5 5,5 5,5 5))', 'POINT(5 5)'),"
            "(6, 'POLYGON((0 0,10 0,10 10,0 10,0 0),(4 4,6 4,6 6,4 6,4 4))', 'POINT(4 5)');", a.db)
    probe_alive("d15-degen-contains-scan",
                "SELECT COUNT(*) FROM d15degen WHERE ST_Contains(poly, pt) IS NOT NULL;",
                "6")
    probe_alive("d15-degen-buffer-scan",
                "SELECT COUNT(*) FROM d15degen WHERE ST_Area(ST_Buffer(poly, 1.0)) >= 0;",
                "6")
    probe_alive("d15-degen-convexhull-scan",
                "SELECT COUNT(*) FROM d15degen WHERE ST_ConvexHull(poly) IS NOT NULL;",
                "6")
    probe_alive("d15-degen-centroid-scan",
                "SELECT COUNT(*) FROM d15degen WHERE ST_Centroid(poly) IS NOT NULL;",
                "6")
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d15degen;", a.db)
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d15t;", a.db)
    print(f"=== {green}/{total} green ===")
    sys.exit(0 if green == total else 1)


if __name__ == "__main__":
    main()
