#!/usr/bin/env python3
"""Generate cuGeo-bridge probe SQL — one SELECT per (case, op), key '<case>.<op>'.

Each probe feeds a one-row cursor of literal geometries into the table
function:
  SELECT '<k>' AS k, t.result AS v
  FROM TABLE(tf_cugeo_st_touches(
      CURSOR(SELECT ST_GeomFromText('<a>',4326), ST_GeomFromText('<b>',4326)))) t;

HeavyDB cannot parse '<TYPE> EMPTY' WKT, so for the null.* cases the empty
side is a computed empty: ST_Intersection of two disjoint unit squares.
PostGIS calls those ops FALSE; the bridge masks any EMPTY input to NULL —
the expected file already encodes NULL, so the probes must produce it.

Usage: python3 gen_probes.py [outdir]
Writes probes_<op>.sql (one statement per line) + probes_all.sql.
"""

import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = [
    os.path.join(HERE, "..", "boundary_oracle", "cases.jsonl"),
    os.path.join(HERE, "cases_extra.jsonl"),
]

# tf name -> output column
OPS = {
    "st_contains": "result", "st_within": "result", "st_covers": "result",
    "st_coveredby": "result", "st_touches": "result", "st_intersects": "intersects",
    "st_disjoint": "result", "st_crosses": "result", "st_overlaps": "result",
    "st_equals": "result", "st_relate": "relate",
    "geog_distance": "distance_m",
}

EMPTY = ("ST_Intersection(ST_GeomFromText("
         "'POLYGON((0 0,1 0,1 1,0 1,0 0))',4326),"
         "ST_GeomFromText('POLYGON((10 10,11 10,11 11,10 11,10 10))',4326))")


def geom(wkt):
    if "EMPTY" in wkt.upper():
        return EMPTY
    return "ST_GeomFromText('%s',4326)" % wkt.replace("'", "''")


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else HERE
    cases = []
    for path in CASES:
        cases.extend(json.loads(l) for l in open(path) if l.strip())
    cases = [c for c in cases if c.get("b_wkt")]
    all_probes = []
    for op, outcol in OPS.items():
        probes = []
        for c in cases:
            key = "%s.%s" % (c["id"], op)
            sql = ("SELECT '%s' AS k, t.\"%s\" AS v FROM TABLE(tf_cugeo_%s("
                   "CURSOR(SELECT %s, %s))) t;"
                   % (key, outcol, op, geom(c["a_wkt"]), geom(c["b_wkt"])))
            probes.append(sql)
        path = os.path.join(outdir, "probes_%s.sql" % op)
        open(path, "w").write("\n".join(probes) + "\n")
        all_probes.extend(probes)
    open(os.path.join(outdir, "probes_all.sql"), "w").write(
        "\n".join(all_probes) + "\n")
    print("%d cases x %d ops = %d probes" % (len(cases), len(OPS), len(all_probes)))


if __name__ == "__main__":
    main()
