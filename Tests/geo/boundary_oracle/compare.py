#!/usr/bin/env python3
"""Compare oracle vs heavydb answers — emits the divergence catalog.

Classification per key:
  match            — identical normalized values
  numeric-close    — both numeric, relative diff <= tol (default 1e-9)
                     — NOT a defect per the comparison contract
  divergence       — both answered, values differ beyond tolerance
                     (predicate booleans differ = EXACT-SEMANTICS divergence,
                     the highest-value finding)
  capability-gap   — heavydb errored, oracle answered (or reverse)
  both-error       — neither answered
  server-down      — heavydb instance died during capture (availability)

Usage: python3 compare.py answers_postgres.csv answers_heavydb.csv [tol]
"""

import csv
import sys

def load(path):
    rows = {}
    for r in csv.DictReader(open(path)):
        rows[r["key"]] = (r["status"], norm_by_op(r["key"], r["value"]))
    return rows

BOOL_OPS = ("contains", "within_rev", "intersects", "disjoint",
            "equals", "dwithin_exact", "dwithin_under", "dwithin_over")

def norm_by_op(key, val):
    op = key.rsplit(".", 1)[-1]
    # heavysql renders SQL NULL as the token "NULL"; psql renders it as an
    # empty field. Both denote the same value — equate them so a NULL-vs-
    # NULL agreement isn't miscounted as a divergence (Phase 4.4 distance-
    # to-EMPTY probes are the first corpus keys that answer NULL at all).
    if val == "NULL":
        return ""
    return val

def isnum(v):
    try:
        float(v); return True
    except (TypeError, ValueError):
        return False

def main():
    pg = load(sys.argv[1])
    hdb = load(sys.argv[2])
    tol = float(sys.argv[3]) if len(sys.argv) > 3 else 1e-9
    keys = sorted(set(pg) | set(hdb))
    cats = {}
    rows = []
    for k in keys:
        ps, pv = pg.get(k, ("missing", ""))
        hs, hv = hdb.get(k, ("missing", ""))
        if hs == "SERVER-DOWN":
            cat = "server-down"
        elif ps == "ok" and hs == "ok":
            if pv == hv:
                cat = "match"
            elif isnum(pv) and isnum(hv):
                a, b = float(pv), float(hv)
                rel = abs(a - b) / max(abs(a), abs(b), 1e-300)
                cat = "numeric-close" if rel <= tol else "divergence"
            else:
                cat = "divergence"
        elif ps != "ok" and hs != "ok":
            cat = "both-error"
        else:
            cat = "capability-gap"
        cats[cat] = cats.get(cat, 0) + 1
        if cat not in ("match", "numeric-close"):
            rows.append((cat, k, ps, pv, hs, hv))
    print("== summary: " + ", ".join("%s %d" % (c, n) for c, n in sorted(cats.items())) + " of %d" % len(keys))
    order = {"divergence": 0, "server-down": 1, "capability-gap": 2, "both-error": 3}
    rows.sort(key=lambda r: (order.get(r[0], 9), r[1]))
    print("\n== divergence catalog")
    for cat, k, ps, pv, hs, hv in rows:
        print("%-15s %-38s oracle[%s]=%s  heavydb[%s]=%s" % (cat, k, ps, pv[:60], hs, hv[:60]))

if __name__ == "__main__":
    main()
