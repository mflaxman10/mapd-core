#!/usr/bin/env python3
"""Generate probe SQL from cases.jsonl — identical SQL for both engines.

Each probe is one statement:  SELECT '<caseid>.<op>' AS k, <expr> AS v;
Unary cases get area/perimeter/length probes; pair cases get the
predicate battery + distance. dwithin cases get radius-exact probes.
Output values are normalized downstream, never edited by hand.
"""

import json
import sys

def gf(wkt):
    return "ST_GeomFromText('%s')" % wkt

def probes_for(case):
    cid, a, b = case["id"], case["a_wkt"], case["b_wkt"]
    out = []
    if b:
        ga, gb = gf(a), gf(b)
        out.append(("contains", "ST_Contains(%s, %s)" % (ga, gb)))
        out.append(("within_rev", "ST_Within(%s, %s)" % (gb, ga)))
        out.append(("intersects", "ST_Intersects(%s, %s)" % (ga, gb)))
        out.append(("disjoint", "ST_Disjoint(%s, %s)" % (ga, gb)))
        out.append(("equals", "ST_Equals(%s, %s)" % (ga, gb)))
        out.append(("distance", "ST_Distance(%s, %s)" % (ga, gb)))
        if cid == "dist.dwithin_boundary":
            out.append(("dwithin_exact", "ST_DWithin(%s, %s, 3.0)" % (ga, gb)))
            out.append(("dwithin_under", "ST_DWithin(%s, %s, 2.999999999999)" % (ga, gb)))
            out.append(("dwithin_over", "ST_DWithin(%s, %s, 3.000000000001)" % (ga, gb)))
    else:
        ga = gf(a)
        if a.startswith(("POLYGON", "MULTIPOLYGON")):
            out.append(("area", "ST_Area(%s)" % ga))
            out.append(("perimeter", "ST_Perimeter(%s)" % ga))
        if a.startswith("LINESTRING"):
            out.append(("length", "ST_Length(%s)" % ga))
    return [(cid, op, sql) for op, sql in out]

def main():
    cases = [json.loads(l) for l in open(sys.argv[1] if len(sys.argv) > 1 else "cases.jsonl")]
    lines = []
    for c in cases:
        for cid, op, sql in probes_for(c):
            key = "%s.%s" % (cid, op)
            lines.append("SELECT '%s' AS k, %s AS v;" % (key, sql))
    out = sys.argv[2] if len(sys.argv) > 2 else "probes.sql"
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("%d probes -> %s" % (len(lines), out))

if __name__ == "__main__":
    main()
