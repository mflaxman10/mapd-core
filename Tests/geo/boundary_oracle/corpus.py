#!/usr/bin/env python3
"""Boundary-case corpus generator — the geosql conformance corpus.

Emits cases.jsonl: one JSON per case with id, family, note, a_wkt, b_wkt.
Cases are PAIRS probed by predicates (ST_Contains/Intersects/Within/
Equals/Disjoint/Distance) plus unary cases probed by area/length.

Design (cuGeo input rules): boundary contact, exact equality edges,
degenerate shapes, duplicates, NULL/EMPTY, family mixing. Coordinates
are small integers/halves wherever possible so the exact answer is
computable by hand — the corpus itself is an exact model.
"""

import json
import sys

CASES = []

def case(cid, family, note, a, b=None):
    CASES.append({"id": cid, "family": family, "note": note,
                  "a_wkt": a, "b_wkt": b})

SQ = "POLYGON((0 0,10 0,10 10,0 10,0 0))"                      # unit square x10
SQ_HOLE = "POLYGON((0 0,10 0,10 10,0 10,0 0),(4 4,6 4,6 6,4 6,4 4))"  # w/ hole
TRI = "POLYGON((0 0,10 0,5 10,0 0))"

# ---- point-in-polygon boundary (the exact-predicate battleground)
case("pip.inside", "point-in-poly", "strictly interior point", SQ, "POINT(5 5)")
case("pip.outside", "point-in-poly", "strictly exterior point", SQ, "POINT(15 5)")
case("pip.on_edge", "point-in-poly", "point exactly on edge midpoint", SQ, "POINT(5 0)")
case("pip.on_vertex", "point-in-poly", "point exactly on vertex", SQ, "POINT(0 0)")
case("pip.on_edge_top", "point-in-poly", "point on top edge", SQ, "POINT(5 10)")
case("pip.eps_in", "point-in-poly", "point 1e-9 inside bottom edge", SQ, "POINT(5 1e-9)")
case("pip.eps_out", "point-in-poly", "point 1e-9 outside bottom edge", SQ, "POINT(5 -1e-9)")
case("pip.eps_in_big", "point-in-poly", "point 1e-6 inside", SQ, "POINT(5 1e-6)")
case("pip.collinear_beyond", "point-in-poly", "collinear with bottom edge, beyond vertex", SQ, "POINT(12 0)")
case("pip.near_vertex_in", "point-in-poly", "epsilon inside at vertex diagonal", SQ, "POINT(1e-9 1e-9)")
# hole interaction
case("hole.in_hole", "point-in-poly", "point inside hole -> not contained", SQ_HOLE, "POINT(5 5)")
case("hole.in_shell", "point-in-poly", "point in shell outside hole -> contained", SQ_HOLE, "POINT(1 1)")
case("hole.on_hole_edge", "point-in-poly", "point exactly on hole edge", SQ_HOLE, "POINT(4 5)")
case("hole.on_hole_vertex", "point-in-poly", "point exactly on hole vertex", SQ_HOLE, "POINT(4 4)")
# triangle — slanted edges stress orientation predicates
case("tri.on_slant", "point-in-poly", "point exactly on slanted edge", TRI, "POINT(5 0)")
case("tri.on_hyp", "point-in-poly", "point exactly on hypotenuse (2.5 5)", TRI, "POINT(2.5 5)")
case("tri.hyp_eps_in", "point-in-poly", "epsilon inside hypotenuse", TRI, "POINT(2.5 4.999999999)")
case("tri.hyp_eps_out", "point-in-poly", "epsilon outside hypotenuse", TRI, "POINT(2.5 5.000000001)")

# ---- polygon/polygon contact
case("pp.corner_touch", "poly-poly", "touch at exactly one corner point",
     SQ, "POLYGON((10 10,20 10,20 20,10 20,10 10))")
case("pp.edge_share", "poly-poly", "share a full edge",
     SQ, "POLYGON((10 0,20 0,20 10,10 10,10 0))")
case("pp.overlap", "poly-poly", "genuine overlap",
     SQ, "POLYGON((5 5,15 5,15 15,5 15,5 5))")
case("pp.identical", "poly-poly", "identical duplicates",
     SQ, SQ)
case("pp.reversed_ring", "poly-poly", "same polygon, reversed ring order",
     SQ, "POLYGON((0 0,0 10,10 10,10 0,0 0))")
case("pp.disjoint", "poly-poly", "strictly disjoint",
     SQ, "POLYGON((20 20,30 20,30 30,20 30,20 20))")
case("pp.contained", "poly-poly", "b strictly inside a",
     SQ, "POLYGON((2 2,4 2,4 4,2 4,2 2))")
case("pp.touch_vertex_edge", "poly-poly", "b vertex touches a edge midpoint",
     SQ, "POLYGON((5 0,7 -2,3 -2,5 0))")

# ---- degenerate shapes
case("deg.zero_width", "degenerate", "zero-width collapsed box",
     "POLYGON((0 0,0 10,0 10,0 0))", "POINT(0 5)")
case("deg.zero_area_tri", "degenerate", "collinear triangle, zero area",
     "POLYGON((0 0,5 0,10 0,0 0))", "POINT(5 0)")
case("deg.point_ring", "degenerate", "ring of repeated single point",
     "POLYGON((5 5,5 5,5 5,5 5))", "POINT(5 5)")
case("deg.selftouch", "degenerate", "figure-eight self-touching ring (invalid)",
     "POLYGON((0 0,10 10,10 0,0 10,0 0))", "POINT(5 5)")

# ---- linestring cases (mixed family)
case("ls.line_on_edge", "mixed", "linestring exactly along polygon edge",
     SQ, "LINESTRING(0 0,10 0)")
case("ls.line_crosses", "mixed", "linestring crossing polygon",
     SQ, "LINESTRING(-5 5,15 5)")
case("ls.line_touch_vertex", "mixed", "linestring endpoint touches vertex",
     SQ, "LINESTRING(0 0,-5 -5)")
case("ls.line_inside", "mixed", "linestring fully interior",
     SQ, "LINESTRING(2 2,8 8)")

# ---- distance exactness (DWithin boundary: r == exact distance)
case("dist.touching", "distance", "corner-touching squares -> distance 0",
     SQ, "POLYGON((10 10,20 10,20 20,10 20,10 10))")
case("dist.point_edge", "distance", "point to edge exact 3.0",
     SQ, "POINT(5 -3)")
case("dist.point_vertex", "distance", "point to vertex exact 5.0 (3-4-5)",
     SQ, "POINT(-3 -4)")
case("dist.point_slant", "distance", "point to slanted line exact sqrt(2)/2*5",
     "LINESTRING(0 0,10 10)", "POINT(5 0)")
case("dist.dwithin_boundary", "distance", "dwithin radius exactly equal to distance",
     SQ, "POINT(13 4)")  # exact distance 3 — probed at r=3.0 and r=2.999999

# ---- multipolygon / family mixing
case("mp.multi", "mixed", "multipolygon containing two disjoint squares",
     "MULTIPOLYGON(((0 0,10 0,10 10,0 10,0 0)),((20 20,30 20,30 30,20 30,20 20)))",
     "POINT(25 25)")
case("mp.multi_boundary", "mixed", "point on boundary of second member",
     "MULTIPOLYGON(((0 0,10 0,10 10,0 10,0 0)),((20 20,30 20,30 30,20 30,20 20)))",
     "POINT(20 25)")

# ---- large/small coordinate magnitude (FP behavior at scale)
case("mag.large_coords", "magnitude", "degree-scale coords (lon/lat-like)",
     "POLYGON((-122.5 37.5,-122.4 37.5,-122.4 37.6,-122.5 37.6,-122.5 37.5))",
     "POINT(-122.45 37.55)")
case("mag.large_on_edge", "magnitude", "on-edge at degree scale",
     "POLYGON((-122.5 37.5,-122.4 37.5,-122.4 37.6,-122.5 37.6,-122.5 37.5))",
     "POINT(-122.45 37.5)")
case("mag.tiny_coords", "magnitude", "millimeter-scale coords",
     "POLYGON((0 0,0.001 0,0.001 0.001,0 0.001,0 0))",
     "POINT(0.0005 0)")

# ---- unary measurement cases (a only)
case("unary.sq_area", "unary", "unit square x10 area 100 perimeter 40", SQ)
case("unary.hole_area", "unary", "square with hole area 96", SQ_HOLE)
case("unary.tri_area", "unary", "triangle area 50", TRI)
case("unary.deg_area", "unary", "collapsed ring area 0", "POLYGON((0 0,0 10,0 10,0 0))")
case("unary.line_len", "unary", "linestring length 10", "LINESTRING(0 0,10 0)")
case("unary.diag_len", "unary", "diagonal length sqrt(200)", "LINESTRING(0 0,10 10)")

# ---- NULL / EMPTY probes (a only; probed as predicates against SQ)
case("null.empty_point", "null-empty", "empty point geometry vs square", SQ, "POINT EMPTY")
case("null.empty_poly", "null-empty", "empty polygon vs square", "POLYGON EMPTY", "POINT(5 5)")

def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "cases.jsonl"
    # sanity: no duplicate ids
    ids = [c["id"] for c in CASES]
    assert len(ids) == len(set(ids)), "duplicate case ids"
    with open(out, "w") as f:
        for c in CASES:
            f.write(json.dumps(c) + "\n")
    print("%d cases -> %s" % (len(CASES), out))

if __name__ == "__main__":
    main()
