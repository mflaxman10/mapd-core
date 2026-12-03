# Geosql divergence catalog — 2026-12-02 (Phase 0 reconnaissance)

Oracle: PostgreSQL 17 + PostGIS 3.5 (docker postgis/postgis:17-3.5, GEOS-backed).
Target: heavydb geo-literal build `392be69143` (install-lerc-test, smoke host :16274).
Corpus: 52 cases / 289 probes (`cases.jsonl`, `probes.sql` — regenerate, never hand-edit).
Captures: `oracle_capture/` (sealed, manifest.json) + `hdb_capture2/`.
Reproduce: `python3 compare.py oracle_capture/answers_postgres.csv hdb_capture2/answers_heavydb.csv`

**Summary: 242 match / 3 numeric-close / 32 divergence / 12 capability-gap of 289.**

## Finding 1 — ST_Contains/ST_Within boundary semantics are incoherent across type combinations (SEVERITY: semantic core)

Point-in-polygon boundary contact is treated as CONTAINED:
- `pip.on_edge` point exactly on edge midpoint: oracle FALSE, heavydb **TRUE** (contains + within_rev)
- `tri.on_slant` point exactly on slanted edge: oracle FALSE, heavydb **TRUE**
- `mag.large_on_edge`, `mag.tiny_coords`: same at degree and millimeter scales

OGC/DE-9IM Contains excludes boundary — oracle is exact. heavydb's
point-in-polygon is covers-flavored. **But** polygon-polygon is the opposite:
- `pp.identical` identical polygons: oracle TRUE (a polygon contains itself), heavydb **FALSE**
- `pp.reversed_ring` same polygon reversed ring: oracle TRUE, heavydb **FALSE**

No single DE-9IM semantics produces both — boundary-inclusive for
point/polygon yet self-excluding for polygon/polygon. Different algorithms
per type combination, violating one-quantity-one-engine: the answer depends
on the operand types, not the geometry.

## Finding 2 — hole boundary handling is internally contradictory (SEVERITY: correctness, verified live)

For a point exactly on a hole edge (`hole.on_hole_edge`, POINT(4 5) in the
holed square) the exact answer: on the polygon's boundary — intersects TRUE,
contains FALSE, within FALSE, disjoint FALSE (oracle agrees). heavydb:

- contains **TRUE** but intersects **FALSE** — contains ⟹ intersects in ANY
  semantics; the engine contradicts itself on the same input pair
- disjoint **TRUE** simultaneously with contains TRUE
- same inversion at hole vertices (`hole.on_hole_vertex`)

Verified live by direct query 2026-12-02 (contains=true, intersects=false).
Root-cause hypothesis for Phase 1+: point-in-polygon-with-hole and
intersects use independent crossing-count implementations that treat hole
rings oppositely.

## Finding 3 — epsilon-scale boundary classification is unreliable in both directions (SEVERITY: exact predicates)

- `pip.near_vertex_in` (1e-9, 1e-9), strictly inside the square: oracle TRUE,
  heavydb **FALSE** — interior point lost near vertex
- `pip.eps_out` (5, -1e-9), strictly outside: oracle intersects FALSE /
  disjoint TRUE / distance 1e-9 — heavydb intersects **TRUE** / disjoint
  FALSE / distance **0** — outside point snapped onto the boundary
- `tri.hyp_eps_in/out` on the slanted hypotenuse: heavydb inverts BOTH —
  inside epsilon classified outside, outside epsilon classified inside
- `tri.hyp_eps_out.distance` oracle 4.47e-10, heavydb 0

Distance snapping to exactly 0 proves this is not only a predicate
tolerance — the distance kernel itself rounds sub-epsilon proximity to
contact. Mechanism refined by direct probe (2026-12-02): the WKT parser
is exact for scientific notation (`1e-9` parses and reads back exactly
via ST_Y), physical storage is float64-exact (`0.123456789012345` and
`-122.456789012` read back bit-exact), and distances down to 1e-8 are
exact — yet (0,0)-(0,1e-9) yields exactly 0. The snapping is in the
kernel arithmetic between 1e-8 and 1e-9, not in parsing, storage, or
output formatting. FP32-evaluation or an explicit epsilon in the
distance/predicate path are the candidates — mechanism is Phase-1
work; the measurement stands either way. This is the measured
exact-predicates gap: boolean answers near boundaries are floating-point
artifacts, not exact verdicts (cuGeo doctrine: predicate answers must
be exact).

## Finding 4 — perimeter excludes hole rings (SEVERITY: semantic, arguable)

`unary.hole_area` square-with-hole: oracle perimeter 48 (40 outer + 8 inner),
heavydb 40. heavydb's ST_Perimeter counts only the shell. PostGIS counts
all rings. Reference semantics say 48; if heavydb keeps shell-only it must
be a documented divergence. (Area agrees: both 96.)

## Finding 5 — degenerate ring intersection (SEVERITY: edge correctness)

`deg.point_ring` repeated-single-point ring vs its own point:
oracle intersects FALSE, heavydb TRUE.

## Capability gaps (classified, not defects)

- `POINT EMPTY` / `POLYGON EMPTY` unparseable — "Could not read geometry
  from text" / "Failed to create geometry from WKT". All 12 gaps are this
  one cause. EMPTY geometry is unsupported input, full stop.
  **RESOLVED Phase 4.4 (2026-12-03):** EMPTY literals now fold to their
  PostGIS-fixed results at plan time — see the Phase 4.4 section.
- PostgreSQL answers NULL for most EMPTY probes; several boolean ops answer
  FALSE. When EMPTY support lands, oracle behavior is already captured here.

## Matches worth noting (the engine is not uniformly wrong)

All strict interior/exterior classification, all overlap/containment of
non-boundary-touching polygons, corner-touch and edge-share polygon pairs,
linestring crossing/containment, multipolygon membership, all non-epsilon
distances (exact matches incl. 3-4-5 triangles and slant distances), area
of holed/degenerate shapes. The divergence surface is specifically
**boundary contact + holes + epsilon scale** — exactly where floating-point
predicates live, as cuGeo's doctrine predicts.


---

# Phase 3.2 rulings — 2026-12-03 (recapture on build b36e86955+boundary)

Each Phase-0 finding ruled: fixed in code, or documented-deferred with
mechanism. Code changes in `QueryEngine/ExtensionFunctionsGeo.hpp`
(mflaxman-layer2 tree → smoke `heavydb-mflaxman-src`); probes added to
`test_null_empty_conformance.py` (3.2b block). Recapture against the
sealed oracle: `compare.py answers_postgres.csv hdb_capture_p32/`.

## Finding 1 — RESOLVED

Boundary semantics are now DE-9IM-consistent in both directions:

- Point/polygon: on-boundary ⇒ contains FALSE, intersects TRUE
  (`pip.on_edge`, `tri.on_slant`, `mag.*` all match oracle). The winding
  function's on-segment early-out previously ran only under
  `kIncludePointOnEdge` and only inside the crossing branches, so a point
  on an edge horizontal at py fell through to the winding count and was
  scored as inside. The on-segment test now runs unconditionally per edge
  in both modes — with an EXACT `cross == 0` test, not the relative
  epsilon: an exact test suffices because the only case that reaches it
  without engaging a crossing branch is the horizontal edge (py == e0y),
  where on-boundary makes the cross product identically zero.
- Polygon/polygon: `ST_Contains_Polygon_Polygon` rewritten —
  `polygon_covers_linestring` + `line_properly_crosses_line` require
  every segment endpoint AND midpoint of poly2's exterior in poly1's
  closure, plus all poly2 holes covered, plus one interior-hit crossing.
  Identical and reversed-ring polygons now contain (TRUE); the old
  `poly_num_rings > 1 → bail false` is gone, so holed poly1 works.
- LineString: contains requires interior intersection (boundary-hugging
  and boundary-crossing lines are covers-not-contains); `ST_Within`
  inherits via the translator rewrite.

## Finding 2 — RESOLVED

`point_in_polygon_impl` (extracted helper, single entry for
contains/intersects/within/disjoint + multipolygon) walks the exterior
ring and each hole ring with the same winding function. On a hole edge
the include-mode pass reports "in ring" while the exclude-mode pass
reports "strictly inside" — the 3-way distinction resolves to
edge-behavior: contains FALSE, intersects TRUE, disjoint FALSE, within
FALSE. Measured: `hole.on_hole_edge` + `hole.on_hole_vertex` now match
the oracle on all four predicates (was contains=TRUE ∧ intersects=FALSE
∧ disjoint=TRUE).

## Finding 3 — PARTIAL; remainder deferred to Phase 4.1 (exact predicates)

What changed: the unconditional on-segment check no longer applies the
`0.003 * edge_vec_magnitude` relative epsilon to exclude-mode results —
`pip.eps_in` / `pip.eps_in_big` interior points are interior again.

What remains (measured, documented, deferred):
- Crossing branches still snap via `tol_zero(is_left, 0.003*|e|²)` —
  `tri.hyp_eps_in/out` on the slanted edge still invert.
- `distance_point_line`/`distance_point_polygon` snap distances <1e-9 to
  exactly 0 (`TOLERANCE_DEFAULT`) — `pip.eps_out.distance`,
  `tri.hyp_eps_out.distance` still report 0 vs oracle 1e-9/4.5e-10.
- `pip.near_vertex_in` vertex-region loss unchanged.

Ruling: tolerance-snapping is heavydb's established predicate doctrine
(`TOLERANCE_DEFAULT=1e-9`, `TOLERANCE_GEOINT32=1e-7` in
`Geospatial/CompressionRuntime.h`). Making boundary classification exact
is Phase 4.1 scope (exact predicates per cuGeo doctrine); the fix here
was scoped to not make snapping WORSE.

## Finding 4 — RESOLVED

`ST_Perimeter_Polygon`, `ST_Perimeter_Polygon_Geodesic`, and
`perimeter_multipolygon` now sum all rings (PostGIS parity):
`unary.hole_area` 40 → 48. Also fixed a latent bug: the old code read
`poly_ring_sizes[0]` through an `int8_t*` — rings with >127 vertices read
garbage; now reinterpreted as `int32_t*`.

## Finding 5 — OPEN (documented, deferred)

`deg.point_ring.intersects` still TRUE vs oracle FALSE — a repeated-
single-point ring vs its own point is classified as intersecting.
Degenerate-input handling is a separate workstream; not a regression
(identical answer on the b36e86955 baseline).

## Capability gap — RESOLVED (Phase 4.4, 2026-12-03)

EMPTY literal parsing landed as plan-time folding (`POINT EMPTY`/
`POLYGON EMPTY` → folded to PostGIS-fixed constants, 12 probes). See
the Phase 4.4 section below.

---

# Phase 4.1 — exact predicate escalation — 2026-12-03 (build a161292949)

Finding 3 closed out. The remaining epsilon divergences all traced to
`tolerance(value)` being used as a *snap* (treat near-zero as exactly
zero) in three places; the fix keeps tolerances as fast-path filters
but escalates to an exact sign computation when a value lands inside
the epsilon band.

Implementation: error-free transformations (Shewchuk-style expansion
arithmetic — `TwoProdFMA` + `TwoSum`), plain `double`, DEVICE-safe, no
long double (nvcc collapses it anyway). Helpers
`exact_sign_ad_minus_cd` / `point_on_segment_exact` sit above
`orientation()` in `ExtensionFunctionsGeo.hpp`; each prior bug site
carries a comment explaining the failure mechanism.

Sites escalated:
- Winding-number crossing branches (`is_left` tol_zero sites): epsilon
  stays as the cheap filter; on a band hit the sign is recovered exactly.
  Fixes `tri.hyp_eps_in/out`, `tri.hyp_eps_out.intersects/disjoint`,
  `pip.near_vertex_in.contains`.
- `polygon_contains_point` xray path: on-edge check and vertex-touch
  check now exact (`point_on_segment_exact`), fixing
  `pip.eps_out.distance` (was snapped to 0 by
  `tol_zero(distance_point_line)`, ~1e-9 absolute).
- `orientation()` itself: the yray redundancy check in the xray path is
  a *veto* (`!yray_intersects → return false`) and its colinear-snap was
  unregistering the real crossing for `pip.near_vertex_in.distance`.
- `distance_point_point_squared` no longer snaps d²<1e-18 to 0 —
  `tri.hyp_eps_out.distance` now reports the true 4.47e-10.

Degenerate-ring resolution (Finding 5): a ring whose every edge is a
zero-length repeat now classifies as empty — all predicates FALSE
(`deg-ring-intersects`/`deg-ring-contains` probes). A point coinciding
with a repeated vertex on an otherwise-real ring resolves by edge
behavior, not vertex-touch.

## Recapture vs sealed oracle (hdb_capture_p41/)

**divergence 1, numeric-close 4, capability-gap 12, match 272 of 289**
(from 32 divergences at Phase 0; 9 after Phase 3.2).

The one remaining divergence is `deg.point_ring.disjoint` — heavydb
TRUE vs oracle FALSE. **Ruling: accepted as principled.** PostGIS's
answer for this invalid input is internally incoherent (intersects
FALSE ∧ disjoint FALSE violates disjoint ≡ ¬intersects); heavydb now
returns the coherent FALSE/TRUE pair. Matching the oracle would require
plumbing a degeneracy signal through the negated disjoint path solely
to reproduce an invalid-geometry quirk.

numeric-close (all ≤ ~1e-16 relative, ordinary ulp noise except as
noted): `tri.hyp_eps_out.distance` (now the true 4.47e-10 vs oracle's
4.47e-10 — was snapped to 0), `pp.disjoint.distance`,
`dist.point_slant.distance`, `unary.diag_len.length`.

Capability gap unchanged: 12 EMPTY-literal probes (parse support
deferred; oracle answers sealed). **→ RESOLVED in Phase 4.4 (next
section): all 12 now fold to their sealed oracle answers.**

---

# Phase 4.4 — EMPTY literal plan-time folding — 2026-12-03

The Phase-0 capability gap closed. EMPTY literals (`POINT EMPTY`,
`POLYGON EMPTY`, etc.) have no physical-column representation —
`GeoTypesFactory::getGeoColumns` still throws on them — but the
PostGIS/OGC result of an EMPTY operand is fixed regardless of the other
argument, so the RelAlg translator detects the literal and folds the
whole expression to a constant before arg translation/codegen.

Mechanism (`QueryEngine/RelAlgTranslatorGeo.cpp`):
- `is_empty_geo_literal(rex)` — recognizes bare `'… EMPTY'` string
  literals and `ST_GeomFromText`/`ST_GeogFromText`/`ST_GeomFromWKB`/
  `ST_GeomFromEWKB` wrappers (unwrapping `ST_SetSRID`/`ST_Transform`),
  with a case-insensitive "EMPTY"-suffix fast reject; emptiness itself
  confirmed via `GeoTypesFactory::createGeoType(...)->isEmpty()`.
- `translateBinaryGeoFunction` — folds all routed ops: contains,
  intersects, within, equals, approx_overlaps → FALSE; disjoint → TRUE;
  distance/maxdistance → NULL constant. Also covers the internal
  rewrites (Within→Contains, Disjoint→!Intersects, Equals→Distance≤0),
  which preserve the folded outcomes.
- `translateTernaryGeoFunction` — DWithin/DFullyWithin → FALSE. Folded
  here rather than in the binary path because the caller wraps the
  distance in a numeric comparison and a folded bool would type-mismatch.
- `translateUnaryGeoPredicate` — ST_IsEmpty → TRUE.
- `translateBinaryGeoPredicate` — GEOS ops (touches, crosses, overlaps,
  covers, coveredby, equals-fallback) → FALSE. ST_Relate is excluded:
  the DE-9IM of EMPTY is pattern-dependent ('FF0FFFF2'-class strings can
  match some patterns), so it keeps the controlled literal-parse error.

Still deferred (no regression — same controlled parse error as before):
bare `SELECT ST_GeomFromText('POINT EMPTY')` projection; EMPTY inside
constructors (ST_Buffer, ST_Intersection args) and accessors (ST_X,
ST_Area — PostGIS returns 0/NULL there); ST_IsValid/ST_IsSimple/ST_IsRing
on EMPTY; ST_Relate on EMPTY. Runtime EMPTY (e.g. intersection of
disjoint polygons) is unaffected — still the WKB.cpp
GEOMETRYCOLLECTION-EMPTY sentinel path.

Validated corpus effect (hdb_capture_p44/, 2026-12-03): `null.empty_*`
12 capability-gap → 0; total posture **284 match / 4 numeric-close / 1
divergence of 289** — the 1 is the ruled-principled
`deg.point_ring.disjoint`. One comparator fix rode along: heavysql
renders SQL NULL as the token "NULL" vs psql's empty field, so
`compare.py`'s `norm_by_op` now equates them (the two
`null.empty_*.distance` probes were the first corpus keys to answer
NULL at all).

---

# Availability matrix results — 2026-12-02 (Phase 0.2)

31 malformed-input probes against the SQL-literal entry path on the same
sacrificial instance: **19 ok / 11 controlled-error / 0 crashes / 0
restarts**. Full data: `av_matrix/availability_results.csv`.

**The literal evaluation path is availability-safe** — garbage WKT, empty
strings, huge/NaN coordinates, degenerate rings and GEOS constructors on
invalid input all yield either an answer or a controlled error. The known
crash classes (GEOS exceptions crossing the C ABI in TF bodies, flatbuffer
operand SEGVs) live in the table-function and physical-column codegen
paths, NOT in literal evaluation — Phase 1 containment is scoped to those
paths. Input-validation semantics for the literal path are a separate
correctness concern (below).

Silent-acceptance findings (all `ok` status, all correctness-relevant):

- `wkt.unclosed_ring` — a 4-point unclosed ring parses and areas as 100
  (auto-closed silently). Lenient ingestion of invalid input, no warning.
- `wkt.nan_coord` / `ext.nan_in_distance` — NaN coordinates accepted
  silently; NaN propagates through distance as NaN. No error, no NULL.
- `wkt.huge_coord` 1e308 accepted; `wkt.tiny_coord` 1e-308 accepted
  (reads back as 0 at display precision but parses).
- `geos.buffer_zero` — zero-width buffer returns area ~5e-15, not EMPTY.
- `geos.intersection_disjoint` — disjoint intersection returns area
  ~7.6e-15 residue instead of exactly-empty.
- `deg.hole_outside_shell` — hole outside shell computes area 0 for the
  whole polygon (invalid input, meaningless output, no error).
- `ext.distance_antipodal` — (-179.999,0)-(179.999,0) distance 359.998
  planar degrees: inline-literal evaluation is planar even at
  antimeridian scale (SRID-dependent semantics live in typed columns —
  the D6 geodesic fix — so literal vs column evaluation can differ, a
  one-quantity-one-engine watch item).
