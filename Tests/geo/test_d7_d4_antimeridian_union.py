#!/usr/bin/env python3
"""D7 antimeridian bounds + D4 union-geo-column regression harness.

D7: DGGS cells crossing the antimeridian must not return inverted/naive
lon bounds from the fused bounds UDFs. Post-fix semantics: conservative
full-width [-180, 180] output for crossing cells; bit-identical naive
bounds for non-crossing cells. Pre-fix behavior: inverted garbage
(xmin > xmax in effect, span ~360).

D4: UNION ALL over geo columns is a controlled planner error, not a crash.
Pins the exact error class and server liveness.

Usage: python3 test_d7_d4_antimeridian_union.py --port 6474 --heavysql /path/to/heavysql
Exit 0 iff all probes green. Run against an instance with the D7 fix binary
for full green; against pre-fix binaries the D7 probes correctly FAIL
(documenting the defect).
"""
import argparse
import subprocess
import sys

def run_sql(hs, port, sql, db="heavyai"):
    r = subprocess.run(
        [hs, "-q", "-u", "admin", "-p", "HyperInteractive", "--port", str(port), db],
        input=sql + "\n", capture_output=True, text=True, timeout=30)
    out = (r.stdout or "").strip()
    err = (r.stderr or "").strip()
    combined = out if out else err
    # strip password warnings
    lines = [l for l in combined.splitlines() if "password" not in l.lower()]
    return "\n".join(lines).strip()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--heavysql", required=True)
    ap.add_argument("--db", default="heavyai")
    a = ap.parse_args()

    green = 0
    total = 0

    def probe(name, ok, detail=""):
        nonlocal green, total
        total += 1
        status = "PASS" if ok else "FAIL"
        if ok:
            green += 1
        print(f"{status}: {name} {detail}")

    def cell(sysname, lonlat_to_cell):
        return lonlat_to_cell

    # ---- D7 probes -----------------------------------------------------
    systems = {
        "H3": ("H3_LonLatToCell(179.9, 0.0, 3)", "H3_CellXMin", "H3_CellXMax"),
        "S2": ("S2_LonLatToCell(179.9, 0.0, 8)", "S2_CellXMin", "S2_CellXMax"),
        "A5": ("A5_LonLatToCell(179.9, 0.0, 3)", "A5_CellXMin", "A5_CellXMax"),
    }
    for sysname, (ctor, xminf, xmaxf) in systems.items():
        sql = f"SELECT {xminf}({ctor}), {xmaxf}({ctor});"
        r = run_sql(a.heavysql, a.port, sql, a.db)
        try:
            parts = r.split("|")
            xmin, xmax = float(parts[0]), float(parts[1])
            # post-fix conservative semantics: crossing cell -> full width
            is_full_width = (xmin <= -179.99999 and xmax >= 179.99999)
            # pre-fix defect: inverted-in-effect naive span (~359.x wide but
            # NOT pinned to +-180) or literally inverted xmin > xmax
            naive_wide = (xmax - xmin) > 300.0 and not is_full_width
            inverted = xmin > xmax
            ok = is_full_width
            detail = f"xmin={xmin} xmax={xmax}"
            if inverted:
                detail += " [INVERTED: pre-fix defect]"
            elif naive_wide:
                detail += " [naive-wide: pre-fix defect]"
            elif not is_full_width:
                detail += " [unexpected narrow range]"
            probe(f"d7-{sysname.lower()}-antimeridian-bounds", ok, detail)
        except (ValueError, IndexError) as e:
            probe(f"d7-{sysname.lower()}-antimeridian-bounds", False, f"parse: {r[:80]}")

    # non-crossing control: CONUS cell must keep tight naive bounds
    for sysname, (ctor_tmpl, xminf, xmaxf) in {
        "H3": ("H3_LonLatToCell(-118.25, 34.15, 8)", "H3_CellXMin", "H3_CellXMax"),
        "S2": ("S2_LonLatToCell(-118.25, 34.15, 8)", "S2_CellXMin", "S2_CellXMax"),
        "A5": ("A5_LonLatToCell(-118.25, 34.15, 8)", "A5_CellXMin", "A5_CellXMax"),
    }.items():
        sql = f"SELECT {xminf}({ctor_tmpl}), {xmaxf}({ctor_tmpl});"
        r = run_sql(a.heavysql, a.port, sql, a.db)
        try:
            parts = r.split("|")
            xmin, xmax = float(parts[0]), float(parts[1])
            tight = 0 < (xmax - xmin) < 5.0 and -180 <= xmin < xmax <= 180
            in_region = xmin < -117.0 and xmax > -119.0
            probe(f"d7-{sysname.lower()}-noncrossing-control", tight and in_region,
                  f"xmin={xmin:.4f} xmax={xmax:.4f} span={xmax-xmin:.4f}")
        except (ValueError, IndexError):
            probe(f"d7-{sysname.lower()}-noncrossing-control", False, f"parse: {r[:80]}")

    # ymin/ymax sanity for crossing cell: lat bounds must stay tight
    sql = "SELECT H3_CellYMin(H3_LonLatToCell(179.9, 0.0, 3)), H3_CellYMax(H3_LonLatToCell(179.9, 0.0, 3));"
    r = run_sql(a.heavysql, a.port, sql, a.db)
    try:
        parts = r.split("|")
        ymin, ymax = float(parts[0]), float(parts[1])
        probe("d7-h3-crossing-lat-tight", -5.0 < ymin < ymax < 5.0,
              f"ymin={ymin:.4f} ymax={ymax:.4f}")
    except (ValueError, IndexError):
        probe("d7-h3-crossing-lat-tight", False, f"parse: {r[:80]}")

    # equator/poles: lat has no seam — crossing the equator must be a
    # normal tight bbox; extreme-lat cells may legitimately span wide lon.
    sql = ("SELECT H3_CellXMin(H3_LonLatToCell(-118.0, 0.0, 5)), "
           "H3_CellXMax(H3_LonLatToCell(-118.0, 0.0, 5)), "
           "H3_CellYMin(H3_LonLatToCell(-118.0, 0.0, 5)), "
           "H3_CellYMax(H3_LonLatToCell(-118.0, 0.0, 5));")
    r = run_sql(a.heavysql, a.port, sql, a.db)
    try:
        p4 = [float(v) for v in r.split("|")]
        xmin, xmax, ymin, ymax = p4
        spans_eq = ymin < 0.0 < ymax
        tight = 0 < (xmax - xmin) < 5.0 and 0 < (ymax - ymin) < 5.0
        probe("d7-h3-equator-spanning", spans_eq and tight,
              f"lon=[{xmin:.4f},{xmax:.4f}] lat=[{ymin:.4f},{ymax:.4f}]")
    except (ValueError, IndexError):
        probe("d7-h3-equator-spanning", False, f"parse: {r[:80]}")

    # polar cells: whatever they return must satisfy 0 < span <= 360 and
    # ymin < ymax — no crash, no inversion.
    sql = ("SELECT H3_CellXMin(H3_LonLatToCell(0.0, 89.0, 3)), "
           "H3_CellXMax(H3_LonLatToCell(0.0, 89.0, 3)), "
           "H3_CellYMin(H3_LonLatToCell(0.0, 89.0, 3)), "
           "H3_CellYMax(H3_LonLatToCell(0.0, 89.0, 3));")
    r = run_sql(a.heavysql, a.port, sql, a.db)
    try:
        p4 = [float(v) for v in r.split("|")]
        ok = p4[0] <= p4[1] and p4[2] < p4[3] and p4[3] <= 90.0
        probe("d7-h3-polar-cell-sane", ok,
              f"lon=[{p4[0]:.3f},{p4[1]:.3f}] lat=[{p4[2]:.3f},{p4[3]:.3f}]")
    except (ValueError, IndexError):
        probe("d7-h3-polar-cell-sane", False, f"parse: {r[:80]}")

    # ---- D4 probes -----------------------------------------------------
    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d4ha;", a.db)
    run_sql(a.heavysql, a.port, "CREATE TABLE d4ha (lon DOUBLE, lat DOUBLE);", a.db)
    run_sql(a.heavysql, a.port, "INSERT INTO d4ha VALUES (-118.25, 34.15);", a.db)

    r = run_sql(a.heavysql, a.port,
        "SELECT g FROM (SELECT ST_Point(lon, lat) AS g FROM d4ha UNION ALL SELECT ST_Point(lon, lat) AS g FROM d4ha) t;",
        a.db)
    is_controlled_error = "geo" in r.lower() and ("union" in r.lower() or "not support" in r.lower())
    probe("d4-union-geo-controlled-error", is_controlled_error, r[:80])

    r = run_sql(a.heavysql, a.port, "SELECT 1;", a.db)
    probe("d4-server-alive-after-union-error", r.strip() == "1", r[:40])

    # the workaround shape must still work: ctor OUTSIDE the union
    r = run_sql(a.heavysql, a.port,
        "SELECT COUNT(*) FROM (SELECT lon, lat FROM d4ha UNION ALL SELECT lon, lat FROM d4ha) t;",
        a.db)
    probe("d4-scalar-union-workaround-shape", r.strip() == "2", r[:40])

    run_sql(a.heavysql, a.port, "DROP TABLE IF EXISTS d4ha;", a.db)

    print()
    print("=" * 50)
    print(f"TOTAL: {green}/{total} green")
    sys.exit(0 if green == total else 1)

if __name__ == "__main__":
    main()
