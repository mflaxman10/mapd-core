# Geo functionality deep review — Phase 0 inventory + Phase 1 gap analysis

Status: DRAFT v1 — extraction-based census, per-item verification pending (Phase 2 harnesses).
Method: grep-level census of `QueryEngine/ExtensionFunctionsGeo.hpp` (execution surface)
and `QueryEngine/RelAlgTranslatorGeo.cpp` (translation/registration surface) on the
heavydb-internal tree, 2026-11-30. The two surfaces DISAGREE in an architecturally
important way — see "The two-tier discovery" below.

## 0a/0b. Type system (verified)

- Full OGC type set: Point, LineString, Polygon, MultiPoint, MultiLineString, MultiPolygon
- Physical encoding: decomposed into fixed encoding parts — compressed coordinate array
  (geo compressor in `Geospatial/Compression*.h`) + size metadata columns. This is the
  load-bearing fact behind every computed-geo limitation: scalar geo functions bind
  encoding PARTS, not geometry values.
- SRID: type-level (GEOMETRY(POLYGON, 4326)); 4326↔900913 conversion exists inline in
  the bitcode (`conv_4326_900913`) — web-mercator is special-cased, general reprojection
  routes through ST_Transform instead.

## 0a. Execution surface census — ExtensionFunctionsGeo.hpp (bitcode tier)

22 distinct ST_ functions implemented as compression-aware bitcode:

| Category | Present |
|---|---|
| Accessors | ST_X, ST_Y, ST_XMin/XMax/YMin/YMax (bounds) |
| Measurement | ST_Area, ST_Length, ST_Perimeter, ST_Distance (incl. `_Geodesic` variants), ST_MaxDistance |
| Predicates | ST_Contains, ST_Intersects, ST_cContains, ST_cIntersects (compressed-input variants), ST_DWithin (incl. `Point_Point_Geodesic`) |
| Serialization | ST_AsText/Wkt/Binary/Wkb (per-type `_cpu_` variants) |
| Derived geometry | ST_Centroid only |
| Transform | ST_Transform (2 mentions — surface narrow) |

**Zero `__gpu_` variants**: geo scalar execution is CPU-only in this tier. (DGGS indexing
functions are GPU-capable but live in a different file — the geo type system itself never
executes on GPU.) Geodesic support exists but is bolted onto specific signatures
(distance/dwithin point variants), not a general geography type — 2 mentions of
spheroid/geography vs 14 of geodesic helpers.

## 0c. Translation surface census — RelAlgTranslatorGeo.cpp

The translator routes a MUCH larger vocabulary (~45 distinct names):
ST_Buffer, ST_ConvexHull, ST_ConcaveHull, ST_Union, ST_Intersection, ST_Difference,
ST_Disjoint, ST_Equals, ST_Within, ST_DFullyWithin, ST_Approx_Overlaps, ST_IsEmpty,
ST_IsValid, ST_Point/PointN/StartPoint/EndPoint, ST_NPoints, ST_NRings, ST_NumGeometries,
ST_SRID, ST_SetSRID, ST_GeomFromText, ST_GeogFromText, ST_IntersectsBox.

### The two-tier discovery (key Phase-0 finding)

The translator knows roughly DOUBLE the function surface the bitcode tier implements.
Open question driving Phase 2: what happens to the non-bitcode functions at execution?
Three hypotheses, in descending order of likelihood: (a) CPU row-wise fallback
implementations exist elsewhere (NOT in Geospatial/ — grep-negative there; candidates:
query execution operators or calcite-rewritten compositions); (b) they translate but fail
at runtime with unsupported/binding errors — i.e., the surface is aspirational and the
gap is a DEFECT population, not a feature set; (c) some are rewrite-only (e.g. ST_Within
= ST_Contains with swapped args, ST_Disjoint = NOT ST_Intersects) — legitimate
compositional coverage. Distinguishing these per-function is Phase-2 work: the
capability matrix cannot be trusted from registration alone. **This is exactly the
class of thing the review exists to catch: the advertised surface and the real surface
are different sizes and nobody has mapped the delta.**

## 0d/1. Gap analysis vs OGC-SFS / PostGIS baseline

### Verifiably absent (neither tier): nothing major — but see decomposition below

The DE-9IM predicate family and constructor family ARE represented in the translator —
so the honest gap statement is not "missing" but "unverified execution paths" for:
Within, Equals, Disjoint, Touches, Crosses, Overlaps, Covers, Relate —
of which only Within/Equals/Disjoint appear even in the translator; **Touches, Crosses,
Overlaps, Covers, ST_Relate are absent everywhere** (the DE-9IM generalization is missing
entirely — no relate-matrix support).

### Confirmed gaps (both tiers silent)

- No geometry-construction functions (ST_MakePoint-exists-as-ST_Point, but no ST_MakeLine,
  no ST_Collect, no hex/grid generators — DGGS constructors are the de facto grid answer)
- No ST_IsValid-based hygiene pipeline despite GEOS validation headers existing
  (`Geospatial/GeosValidation.h` — ingress-only?)
- No geography type — geodesic math is per-function-patchwork; distance in 4326 is
  planar-degrees unless the specific `_Geodesic` variant is hit (correctness trap
  for users: same query shape, different semantics by overload resolution)
- No spatial index — brute-force scan confirmed by design; the DGGS cell-filter fusion
  work IS the indexing roadmap de facto
- Variable-length kernel-intermediate wall: no computed geo can flow through fused
  execution (the DGGS saga's root cause) — architecturally confirmed this session

### Integration-layer gaps (from this session's validated archaeology)

- Constructor expressions can't bind downstream geo scalar functions (negative result,
  dggs_bounds_matrix.py) — bounds fusion is the chosen answer, in flight
- UNION ALL forbids geo columns — blocks multi-resolution view elegance
- Planner merges constructors into groupby with crash/perf collapse — double-nesting
  mandatory, undocumented in any user-facing way
- Calcite doesn't push res filters into union branches — all-resolutions compute
- Rendering reads physical geo only — dyn views need the column-injection conventions

## Phase 1 priority-shape preview (full scoring in Phase 4)

1. **Verify the phantom half of the surface** — the translator/bitcode delta is the
   cheapest highest-information next step: ~15 functions each need one red/green probe.
2. **Geodesic-semantics trap** — planar-degrees vs geodesic behavior varying by overload
   is a silent-wrong-answer generator; arguably worse than a missing function.
3. **DGGS-as-index fusion completion** — already in flight, highest architectural centrality.
4. DE-9IM completion (Touches/Crosses/Overlaps/Covers/Relate) — real but user-impact
   unproven; firescore workloads use Contains/Intersects almost exclusively.

## Corrections from Phase-2 probing (2026-11-30)

The census measured bitcode registration only. Production probe results
supercede two findings:

1. **The 45-vs-22 delta is mostly GEOS-runtime-dispatched, not broken.**
   Probe-verified executing correctly: ST_Within, ST_Equals, ST_IsValid,
   ST_Disjoint, ST_Touches, ST_Covers, ST_Crosses, ST_Overlaps, ST_DWithin,
   ST_Buffer, ST_ConvexHull, ST_Union, ST_Intersection, ST_Difference.
   Sole confirmed absence: ST_Relate. See phase2-defect-ledger.md D12/D13.
2. **DE-9IM is less incomplete than the census suggested** — Touches/
   Crosses/Overlaps/Covers all execute through the GEOS dispatch tier.
3. **The geodesic finding is confirmed and sharpened** — see ledger D6:
   the model keys off SRID metadata not type, producing silent planar-
   degrees answers and a unit flip when the default SRID is restated.
